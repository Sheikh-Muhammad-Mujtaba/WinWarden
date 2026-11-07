#include "platform/patterns.hpp"
#include "platform/file_probe.hpp"
#include "platform/local_paths.hpp"
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSet>
#include <filesystem>
#include <memory>
#ifdef ZERODAY_HAVE_YARAX
extern "C" {
#include <yara_x.h>
}
#endif
namespace zeroday {
bool patternEngineAvailable() {
#ifdef ZERODAY_HAVE_YARAX
    return true;
#else
    return false;
#endif
}
QVariantMap collectPatterns(const QString& root, std::atomic_bool& cancelled, const Progress& progress, const QString& excludedRoot) {
    QVariantList findings, coverage;
    quint64 checked = 0, files = 0, entries = 0, directories = 0, bytes = 0, gaps = 0;
    auto gap = [&](const QString& path, const QString& reason) {
        if (++gaps <= 500) coverage.append(QVariantMap{{"check", QString("pattern-gap-%1").arg(gaps)}, {"state", "partial"}, {"reason", path + ": " + reason}});
    };
    auto report = [&](const QString& state, const QString& reason) {
        coverage.append(QVariantMap{{"check", "patterns"}, {"state", state}, {"reason", reason}});
        return QVariantMap{{"module", "patterns"}, {"checked", QVariant::fromValue(checked)}, {"findings", findings}, {"coverage", coverage},
            {"root", root}, {"filesConsidered", QVariant::fromValue(files)}, {"directories", QVariant::fromValue(directories)},
            {"entries", QVariant::fromValue(entries)}, {"bytesRead", QVariant::fromValue(bytes)}, {"gapCount", QVariant::fromValue(gaps)},
            {"engine", "YARA-X 1.21.0"}, {"ruleRevision", "zero-breach 1c7e9b6"}};
    };
    if (cancelled) return report("cancelled", "Cancelled before reading files");
#ifndef ZERODAY_HAVE_YARAX
    Q_UNUSED(progress); Q_UNUSED(excludedRoot); Q_UNUSED(gap);
    return report("unsupported", "This build does not include the optional YARA-X engine");
#else
    const auto problem = localPathProblem(root);
    if (!problem.isEmpty() || !QFileInfo(root).isDir()) return report("failed", "Choose a local folder/drive: " + problem);
    auto engineError = [] { const auto* message = yrx_last_error(); return message ? QString::fromUtf8(message) : QString("YARA-X initialization failed"); };
    YRX_COMPILER* rawCompiler = nullptr;
    if (yrx_compiler_create(YRX_DISABLE_INCLUDES, &rawCompiler) != YRX_SUCCESS) return report("failed", engineError());
    std::unique_ptr<YRX_COMPILER, decltype(&yrx_compiler_destroy)> compiler(rawCompiler, yrx_compiler_destroy);
    for (const auto* filename : {"apt_candiru.yar", "win_devilstongue_auto.yar"}) {
        QFile source(":/patterns/" + QString::fromLatin1(filename));
        if (!source.open(QIODevice::ReadOnly)) return report("failed", "Bundled rule unavailable");
        const auto rule = source.readAll();
        if (yrx_compiler_add_source(compiler.get(), rule.constData()) != YRX_SUCCESS) return report("failed", engineError());
    }
    std::unique_ptr<YRX_RULES, decltype(&yrx_rules_destroy)> rules(yrx_compiler_build(compiler.get()), yrx_rules_destroy);
    if (!rules || yrx_rules_count(rules.get()) != 2) return report("failed", "Expected exactly two pinned rules");
    YRX_SCANNER* rawScanner = nullptr;
    if (yrx_scanner_create(rules.get(), &rawScanner) != YRX_SUCCESS) return report("failed", engineError());
    std::unique_ptr<YRX_SCANNER, decltype(&yrx_scanner_destroy)> scanner(rawScanner, yrx_scanner_destroy);
    QStringList matches;
    auto onMatch = [](const YRX_RULE* rule, void* data) {
        const uint8_t* identifier = nullptr; size_t length = 0;
        if (yrx_rule_identifier(rule, &identifier, &length) == YRX_SUCCESS)
            static_cast<QStringList*>(data)->append(QString::fromUtf8(reinterpret_cast<const char*>(identifier), static_cast<qsizetype>(length)));
    };
    if (yrx_scanner_on_matching_rule(scanner.get(), onMatch, &matches) != YRX_SUCCESS ||
        yrx_scanner_set_timeout(scanner.get(), 5) != YRX_SUCCESS) return report("failed", engineError());
    QFile provenanceFile(":/patterns/PROVENANCE.json");
    if (!provenanceFile.open(QIODevice::ReadOnly)) return report("failed", "Rule provenance unavailable");
    const auto provenance = QJsonDocument::fromJson(provenanceFile.readAll()).toVariant().toMap().value("rules").toList();
    QHash<QString, QVariantMap> metadata;
    for (const auto& item : provenance) metadata.insert(item.toMap().value("identifier").toString(), item.toMap());
    struct Directory { QString path; int depth; };
    QList<Directory> pending{{root, 0}};
    const QSet<QString> pruned{"cache", "cache_data", "gpucache", "code cache", "node_modules", ".git", "servicepackfiles", "winsxs"};
    QSet<QString> identities;
    QElapsedTimer throttle, elapsed; throttle.start(); elapsed.start();
    constexpr quint64 fileLimit = 1024 * 1024, totalLimit = 256 * 1024 * 1024;
    bool bounded = false;
    while (!pending.isEmpty() && !cancelled && !bounded) {
        const auto directory = pending.takeLast();
        const auto directoryProblem = localPathProblem(directory.path);
        if (!directoryProblem.isEmpty()) { gap(directory.path, directoryProblem); continue; }
        if (directory.depth >= 64 || ++directories > 20000) { gap(directory.path, "Directory/depth limit reached"); continue; }
        std::error_code error;
        std::filesystem::directory_iterator iterator(std::filesystem::path(directory.path.toStdWString()), error), end;
        if (error) { gap(directory.path, QString::fromStdString(error.message())); continue; }
        while (iterator != end && !cancelled) {
            if (entries >= 100000 || files >= 50000 || bytes + fileLimit > totalLimit || findings.size() >= 10000 || elapsed.elapsed() >= 300000) {
                gap(root, "Entry/file/byte/finding or five-minute session limit reached"); bounded = true; break;
            }
            ++entries;
            const auto path = QDir::fromNativeSeparators(QString::fromStdWString(iterator->path().wstring()));
            iterator.increment(error);
            if (error) { gap(directory.path, QString::fromStdString(error.message())); error.clear(); }
            if (!excludedRoot.isEmpty() && (path.compare(excludedRoot, Qt::CaseInsensitive) == 0 || path.startsWith(excludedRoot + '/', Qt::CaseInsensitive))) {
                gap(path, "Application database/vault excluded"); continue;
            }
            const auto pathProblem = localPathProblem(path);
            if (!pathProblem.isEmpty()) { gap(path, pathProblem); continue; }
            const QFileInfo info(path);
            if (info.isDir()) {
                if (pruned.contains(info.fileName().toLower())) gap(path, "Directory excluded by bounded pattern scope");
                else if (pending.size() >= 20000) { gap(path, "Pending directory limit reached"); bounded = true; break; }
                else pending.append({path, directory.depth + 1});
                continue;
            }
            ++files;
            if (!info.isFile() || info.size() > static_cast<qint64>(fileLimit)) { gap(path, "Not a regular file or exceeds 1 MiB pattern cap"); continue; }
            const auto identity = fileIdentity(path);
            if (!identity.isEmpty() && identities.contains(identity)) continue;
            QByteArray data;
            const auto file = probeLocalFile(path, cancelled, fileLimit, false, &data);
            // Reserve the full bounded read on failure; do not undercount incomplete I/O.
            bytes += file.contains("problem") ? fileLimit : file.value("size").toULongLong();
            if (file.contains("problem")) { gap(path, file.value("problem").toString()); continue; }
            identities.insert(file.value("identity").toString());
            matches.clear();
            const auto result = yrx_scanner_scan(scanner.get(), reinterpret_cast<const uint8_t*>(data.constData()), static_cast<size_t>(data.size()));
            if (cancelled) break;
            if (result != YRX_SUCCESS) { gap(path, result == YRX_SCAN_TIMEOUT ? "Pattern timeout; no complete result" : engineError()); continue; }
            ++checked;
            for (const auto& rule : matches) {
                const auto meta = metadata.value(rule);
                findings.append(QVariantMap{{"location", path}, {"indicator", rule}, {"ruleId", rule}, {"ruleVersion", "1.21.0/1c7e9b6"},
                    {"tier", "research-pattern"}, {"evidence", "file-pattern"}, {"verdict", "needs_review"},
                    {"source", meta.value("source")}, {"author", meta.value("author")}, {"license", meta.value("license")},
                    {"filePath", path}, {"fileSha256", file.value("sha256")}, {"fileIdentity", file.value("identity")}, {"fileSize", file.value("size")},
                    {"explanation", "Pinned research rule " + rule + " matched. Author: " + meta.value("author").toString() +
                        "; license: " + meta.value("license").toString() + ". Requires investigation; not exact sample identity or confirmation of infection."}});
            }
            if (throttle.elapsed() >= 100) { progress(QString("Pattern checks: %1 files, %2 bytes; %3 coverage gaps").arg(checked).arg(bytes).arg(gaps)); throttle.restart(); }
        }
    }
    return report(cancelled ? "cancelled" : gaps ? "partial" : "completed",
        QString("%1 complete pattern checks; %2 gaps. Two pinned rules, 1 MiB/file, 256 MiB/session, 5 s engine timeout/file; no archive unpacking.").arg(checked).arg(gaps));
#endif
}
}
