#include "platform/docker_cli.hpp"

#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <algorithm>

#ifdef Q_OS_WIN
#include <windows.h>
#include <shlobj.h>
#endif

namespace zeroday {
namespace {

constexpr int kProbeTimeoutMs = 15000;
constexpr int kListTimeoutMs = 60000;
constexpr int kVerboseDfTimeoutMs = 120000;

std::string std8(const QString& text) { return text.toStdString(); }

QList<QJsonObject> jsonLines(const QByteArray& data) {
    QList<QJsonObject> out;
    for (const auto& line : data.split('\n')) {
        const auto trimmed = line.trimmed();
        if (trimmed.isEmpty()) continue;
        const auto doc = QJsonDocument::fromJson(trimmed);
        if (doc.isObject()) out << doc.object();
    }
    return out;
}

QString text(const QJsonObject& object, const char* key) { return object.value(QLatin1String(key)).toString().trimmed(); }

std::uint64_t size(const QString& value, bool* known = nullptr) {
    const auto parsed = docker::parse_size(std8(value));
    if (known) *known = parsed.has_value();
    return parsed.value_or(0);
}

QString firstLine(const QString& value) {
    const auto lines = value.split(u'\n', Qt::SkipEmptyParts);
    return lines.isEmpty() ? QString() : lines.first().trimmed();
}

} // namespace

QString dockerExecutable() {
#ifdef Q_OS_WIN
    PWSTR known = nullptr;
    QString root;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_ProgramFilesX64, KF_FLAG_DONT_VERIFY, nullptr, &known))) root = QString::fromWCharArray(known);
    CoTaskMemFree(known);
    if (root.isEmpty()) return {};
    const auto path = QDir(QDir::fromNativeSeparators(root)).filePath(QStringLiteral("Docker/Docker/resources/bin/docker.exe"));
    const QFileInfo info(path);
    return info.isFile() && !info.isSymLink() ? info.absoluteFilePath() : QString();
#else
    return {};
#endif
}

DockerRunner processDockerRunner(const QString& executable) {
    return [executable](const QStringList& arguments, int timeoutMs) {
        DockerRun run;
        QProcess process;
#ifdef Q_OS_WIN
        process.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* args) { args->flags |= CREATE_NO_WINDOW; });
#endif
        process.start(executable, arguments, QIODevice::ReadOnly);
        if (!process.waitForStarted(kProbeTimeoutMs)) {
            run.error = process.errorString();
            return run;
        }
        run.started = true;
        if (!process.waitForFinished(timeoutMs)) {
            run.timedOut = true;
            process.kill();
            process.waitForFinished(kProbeTimeoutMs);
        }
        run.output = process.readAllStandardOutput();
        run.error = QString::fromUtf8(process.readAllStandardError()).trimmed();
        run.exitCode = process.exitStatus() == QProcess::NormalExit ? process.exitCode() : -1;
        return run;
    };
}

QList<docker::Item> parseDockerContainers(const QByteArray& data) {
    QList<docker::Item> out;
    for (const auto& row : jsonLines(data)) {
        docker::Item item;
        item.kind = docker::Kind::container;
        item.id = std8(text(row, "ID"));
        if (!docker::valid_object_id(item.id)) continue;
        item.name = std8(text(row, "Names"));
        item.running = text(row, "State").compare(QStringLiteral("running"), Qt::CaseInsensitive) == 0 ||
                       text(row, "State").compare(QStringLiteral("restarting"), Qt::CaseInsensitive) == 0 ||
                       text(row, "State").compare(QStringLiteral("paused"), Qt::CaseInsensitive) == 0;
        item.detail = std8(QStringLiteral("%1 · %2").arg(text(row, "Image"), text(row, "Status")));
        item.refs = {std8(text(row, "Image"))};  // the image it uses, for matching only
        item.bytes = size(text(row, "Size"), &item.size_known);
        out << item;
    }
    return out;
}

QList<docker::Item> parseDockerImages(const QByteArray& data, const QList<docker::Item>& containers) {
    // One row per tag; rows with the same ID are one image.
    QList<docker::Item> out;
    QHash<QString, int> byId;
    for (const auto& row : jsonLines(data)) {
        auto id = text(row, "ID");
        if (!id.startsWith(QStringLiteral("sha256:"))) id.prepend(QStringLiteral("sha256:"));
        if (!docker::valid_object_id(std8(id))) continue;
        const auto repo = text(row, "Repository"), tag = text(row, "Tag");
        const bool tagged = !repo.isEmpty() && repo != QStringLiteral("<none>") && !tag.isEmpty() && tag != QStringLiteral("<none>");
        const auto ref = tagged ? repo + u':' + tag : QString();
        if (const auto found = byId.find(id); found != byId.end()) {
            auto& item = out[*found];
            if (tagged) {
                item.refs.push_back(std8(ref));
                item.name += ", " + std8(ref);
            }
            continue;
        }
        docker::Item item;
        item.kind = docker::Kind::image;
        item.id = std8(id);
        item.name = tagged ? std8(ref) : std8(QStringLiteral("<untagged> %1").arg(id.mid(7, 12)));
        if (tagged) item.refs.push_back(std8(ref));
        item.detail = std8(QStringLiteral("Created %1").arg(text(row, "CreatedSince")));
        item.bytes = size(text(row, "Size"), &item.size_known);
        byId.insert(id, static_cast<int>(out.size()));
        out << item;
    }
    // Containers name their image by tag or by (short) ID; count matches as users.
    for (auto& image : out) {
        const auto shortId = QString::fromStdString(image.id).mid(7, 12);
        for (const auto& container : containers) {
            const auto used = QString::fromStdString(container.refs.empty() ? std::string() : container.refs.front());
            const bool match = std::any_of(image.refs.begin(), image.refs.end(), [&](const std::string& ref) {
                return used == QString::fromStdString(ref) || (used + QStringLiteral(":latest")) == QString::fromStdString(ref);
            }) || (!used.isEmpty() && (QString::fromStdString(image.id).contains(used) || used.startsWith(shortId)));
            if (match) ++image.users;
        }
        image.detail += image.users ? std8(QStringLiteral(" · used by %1 container(s)").arg(image.users)) : std8(QStringLiteral(" · not used by any container"));
    }
    return out;
}

QList<docker::Item> parseDockerVolumes(const QByteArray& volumeLines, const QByteArray& verboseDf) {
    // Sizes and link counts come from the "Local Volumes space usage" table of
    // `docker system df -v`, whose --format is ignored with --verbose.
    QHash<QString, QPair<int, QString>> table;
    bool inVolumes = false, header = false;
    static const QRegularExpression spaces(QStringLiteral("\\s+"));
    for (const auto& raw : QString::fromUtf8(verboseDf).split(u'\n')) {
        const auto line = raw.trimmed();
        if (line.startsWith(QStringLiteral("Local Volumes space usage"), Qt::CaseInsensitive)) { inVolumes = true; header = false; continue; }
        if (!inVolumes) continue;
        if (line.isEmpty()) { if (header) break; continue; }
        if (!header) { header = true; continue; }  // VOLUME NAME  LINKS  SIZE
        const auto parts = line.split(spaces, Qt::SkipEmptyParts);
        if (parts.size() < 3) continue;
        table.insert(parts.first(), {parts.at(1).toInt(), parts.mid(2).join(QString())});
    }
    QList<docker::Item> out;
    for (const auto& row : jsonLines(volumeLines)) {
        docker::Item item;
        item.kind = docker::Kind::volume;
        const auto name = text(row, "Name");
        item.id = item.name = std8(name);
        if (!docker::valid_volume_name(item.id)) continue;
        item.detail = std8(QStringLiteral("Driver %1").arg(text(row, "Driver")));
        if (const auto found = table.find(name); found != table.end()) {
            item.users = found->first;
            item.bytes = size(found->second, &item.size_known);
            item.detail += std8(item.users ? QStringLiteral(" · used by %1 container(s)").arg(item.users) : QStringLiteral(" · not used by any container"));
        } else {
            item.users = -1;
            item.size_known = false;
        }
        out << item;
    }
    return out;
}

std::optional<docker::Item> parseDockerBuildCache(const QByteArray& data) {
    for (const auto& row : jsonLines(data)) {
        if (text(row, "Type").compare(QStringLiteral("Build Cache"), Qt::CaseInsensitive) != 0) continue;
        docker::Item item;
        item.kind = docker::Kind::build_cache;
        item.name = "Build cache";
        item.bytes = size(text(row, "Reclaimable"), &item.size_known);
        item.detail = std8(QStringLiteral("%1 in total; the part no build is using is removed").arg(text(row, "Size")));
        return item;
    }
    return std::nullopt;
}

DockerInventory readDockerInventory(const DockerRunner& run) {
    DockerInventory inventory;
    if (!run) {
        inventory.message = QObject::tr("Docker Desktop isn't installed on this PC.");
        return inventory;
    }
    const auto probe = run({QStringLiteral("version"), QStringLiteral("--format"), QStringLiteral("{{.Server.Version}}")}, kProbeTimeoutMs);
    if (!probe.started) {
        inventory.state = DockerState::failed;
        inventory.message = QObject::tr("The Docker command could not be started: %1").arg(probe.error);
        return inventory;
    }
    if (probe.exitCode != 0 || probe.timedOut) {
        inventory.state = DockerState::not_running;
        inventory.message = QObject::tr("Docker Desktop isn't running. Start it, then select Check Docker again.");
        if (!probe.error.isEmpty()) inventory.message += QStringLiteral(" (") + firstLine(probe.error) + u')';
        return inventory;
    }
    inventory.state = DockerState::ready;
    inventory.serverVersion = QString::fromUtf8(probe.output).trimmed();
    const auto list = [&](const QStringList& args, int timeout, const QString& what) -> QByteArray {
        const auto result = run(args, timeout);
        if (!result.started || result.timedOut || result.exitCode != 0) {
            inventory.gaps << QObject::tr("%1 could not be listed%2").arg(what, result.error.isEmpty() ? QString() : QStringLiteral(": ") + firstLine(result.error));
            return {};
        }
        return result.output;
    };
    const auto json = QStringLiteral("json");
    const auto containers = parseDockerContainers(list({QStringLiteral("container"), QStringLiteral("ls"), QStringLiteral("--all"), QStringLiteral("--no-trunc"),
                                                        QStringLiteral("--size"), QStringLiteral("--format"), json}, kListTimeoutMs, QObject::tr("Containers")));
    const auto images = parseDockerImages(list({QStringLiteral("image"), QStringLiteral("ls"), QStringLiteral("--no-trunc"), QStringLiteral("--format"), json},
                                               kListTimeoutMs, QObject::tr("Images")), containers);
    const auto volumeList = list({QStringLiteral("volume"), QStringLiteral("ls"), QStringLiteral("--format"), json}, kListTimeoutMs, QObject::tr("Volumes"));
    const auto verbose = volumeList.trimmed().isEmpty() ? QByteArray()
        : list({QStringLiteral("system"), QStringLiteral("df"), QStringLiteral("--verbose")}, kVerboseDfTimeoutMs, QObject::tr("Volume sizes"));
    const auto volumes = parseDockerVolumes(volumeList, verbose);
    const auto cache = parseDockerBuildCache(list({QStringLiteral("system"), QStringLiteral("df"), QStringLiteral("--format"), json}, kListTimeoutMs, QObject::tr("Build cache")));
    for (auto container : containers) {
        container.refs.clear();  // the image reference was for matching only
        inventory.items << container;
    }
    inventory.items << images << volumes;
    if (cache) inventory.items << *cache;
    return inventory;
}

} // namespace zeroday
