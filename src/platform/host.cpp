#include "platform/collectors.hpp"
#include "platform/local_paths.hpp"
#include "platform/file_probe.hpp"
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QHostAddress>
#include <QProcess>
#include <QRegularExpression>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#ifdef Q_OS_WIN
#define NOMINMAX
#include <windows.h>
#endif

namespace zeroday {
QVariantMap collectHosts(const IndicatorStore& indicators, std::atomic_bool& cancel, const Progress& progress,
                         const QString& hostsFixture, const QString& dnsFixture, const QString& driverFixture) {
    QVariantList findings, coverage, observations; int checked = 0, blocked = 0;
    auto cover = [&](const QString& check, const QString& state, const QString& reason) {
        coverage.append(QVariantMap{{"check", check}, {"state", state}, {"reason", reason}});
    };
    auto match = [&](const QString& text, const QString& location, const QString& evidence, const QString& why) {
        ++checked;
        for (const auto& item : indicators.matchText(text))
            findings.append(QVariantMap{{"location", location}, {"indicator", item.value}, {"tier", item.tier},
                {"source", item.source}, {"confidence", item.confidence}, {"evidence", evidence},
                {"verdict", "needs_review"}, {"explanation", why}});
    };
    QString hosts = hostsFixture, dns = dnsFixture, driver = driverFixture;
#ifdef Q_OS_WIN
    wchar_t system[MAX_PATH + 1]{};
    const auto length = GetSystemDirectoryW(system, MAX_PATH);
    const auto directory = length > 0 && length < MAX_PATH ? QString::fromWCharArray(system) : QString{};
    if (hosts.isEmpty() && !directory.isEmpty()) hosts = directory + "/drivers/etc/hosts";
    if (hostsFixture.isEmpty() && !cancel && !directory.isEmpty()) {
        progress("Reading the local DNS cache");
        QProcess process;
        process.start(directory + "/WindowsPowerShell/v1.0/powershell.exe",
            {"-NoProfile", "-NonInteractive", "-Command",
             "[Console]::OutputEncoding=[System.Text.UTF8Encoding]::new(); $ErrorActionPreference='Stop'; @(Get-DnsClientCache | Select-Object Entry,Name,Data,Type) | ConvertTo-Json -Depth 3 -Compress"}, QIODevice::ReadOnly);
        QElapsedTimer elapsed; elapsed.start();
        QByteArray bytes; bool exceeded = false;
        while (!cancel && elapsed.elapsed() < 15000 && process.state() != QProcess::NotRunning) {
            process.waitForFinished(100);
            bytes += process.readAllStandardOutput();
            process.readAllStandardError();
            if (bytes.size() > 16 * 1024 * 1024) { exceeded = true; break; }
        }
        if (process.state() != QProcess::NotRunning) { process.kill(); process.waitForFinished(1000); }
        bytes += process.readAllStandardOutput();
        const bool ok = !cancel && !exceeded && elapsed.elapsed() < 15000 && process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0;
        if (ok) dns = QString::fromUtf8(bytes);
        cover("dns-cache", cancel ? "cancelled" : ok ? "completed" : "failed",
            ok ? "Passive local DNS cache snapshot; may miss expired records; no domains resolved" : "DNS cache command unavailable, timed out, cancelled or exceeded 16 MiB");
    }
    if (hostsFixture.isEmpty() && !cancel) {
        const auto events = collectDnsEvents(indicators, cancel, progress);
        checked += events.value("checked").toInt(); findings += events.value("findings").toList(); coverage += events.value("coverage").toList();
    }
    if (hostsFixture.isEmpty() && !directory.isEmpty()) driver = directory + "/drivers/HW.sys";
#else
    if (hosts.isEmpty()) hosts = "/etc/hosts";
    if (hostsFixture.isEmpty()) cover("dns-cache", "unsupported", "Platform DNS cache collection is unavailable");
#endif
    if (!cancel && !driver.isEmpty()) {
        if (!QFileInfo::exists(driver)) cover("fixed-driver-path", "completed", "Known driver path is absent");
        else {
            const auto probe = probeLocalFile(driver, cancel);
            observations.append(probe); ++checked;
            if (probe.contains("problem")) cover("fixed-driver-path", cancel ? "cancelled" : "partial", probe.value("problem").toString());
            else {
                cover("fixed-driver-path", "completed", "Known-path file fingerprint checked; same name alone is not a finding. Signature policy is offline.");
                if (const auto* indicator = indicators.matchHash(probe.value("sha256").toString()))
                    findings.append(QVariantMap{{"location", driver}, {"indicator", indicator->value}, {"tier", indicator->tier}, {"source", indicator->source}, {"confidence", indicator->confidence},
                        {"evidence", "on-disk"}, {"verdict", indicator->tier == "vuln-driver" ? "needs_review" : "known_malicious"},
                        {"fileSha256", probe.value("sha256")}, {"fileIdentity", probe.value("identity")}, {"fileSize", probe.value("size")}, {"filePath", driver},
                        {"explanation", indicator->tier == "vuln-driver" ? "Exact published vulnerable-driver hash. Legitimate software can install this file; presence is not proof of spyware." : "Complete known-path fingerprint matches a published sample. Execution is not established."}});
            }
        }
    }
    if (!cancel && !dns.trimmed().isEmpty()) {
        QJsonParseError error;
        const auto data = QJsonDocument::fromJson(dns.toUtf8(), &error);
        if (error.error != QJsonParseError::NoError || (!data.isArray() && !data.isObject())) cover("dns-cache-format", "failed", "DNS cache provider did not return valid JSON metadata");
        else {
            const auto rows = data.isArray() ? data.array() : QJsonArray{data.object()};
            for (const auto& value : rows) {
                if (cancel) break;
                if (!value.isObject()) { cover("dns-cache-format", "partial", "Malformed DNS metadata row"); continue; }
                const auto row = value.toObject();
                const auto addressText = row.value("Data").toVariant().toString().trimmed();
                const QHostAddress address(addressText);
                if (address.isLoopback() || addressText == "0.0.0.0" || addressText == "::") { ++checked; ++blocked; continue; }
                match(row.value("Entry").toString() + " " + row.value("Name").toString() + " " + addressText, "Local DNS cache", "dns-record",
                    "Indicator occurs in this boot's DNS cache. Hosts-file preload and expired records limit interpretation; no successful connection is established.");
            }
        }
    }
    if (!cancel) {
        progress("Reading hosts-file configuration");
        QFile file(hosts);
        if (!localPathProblem(hosts).isEmpty() || !file.open(QIODevice::ReadOnly))
            cover("hosts", "failed", "Local hosts file unavailable or path refused");
        else {
            const auto bytes = file.read(4 * 1024 * 1024);
            for (const auto& raw : QString::fromUtf8(bytes).split('\n')) {
                if (cancel) break;
                const auto line = raw.section('#', 0, 0).trimmed();
                const auto parts = line.split(QRegularExpression("\\s+"), Qt::SkipEmptyParts);
                if (parts.size() < 2) continue;
                const QHostAddress address(parts[0]);
                if (address.isNull() && parts[0] != "0.0.0.0") continue;
                const bool protective = address.isLoopback() || parts[0] == "0.0.0.0" || parts[0] == "::";
                if (protective) { ++checked; continue; }
                match(parts.mid(1).join(' '), hosts, "configured", "Hosts entry configures resolution for an indicator; execution or contact is not established.");
            }
            cover("hosts", cancel ? "cancelled" : file.atEnd() && file.error() == QFileDevice::NoError ? "completed" : "partial", "Read-only hosts configuration; 4 MiB limit. Protective loopback/unspecified mappings do not create findings.");
        }
    }
    if (cancel) cover("host-cancel", "cancelled", "Remaining host checks not performed");
    return {{"module", "host"}, {"checked", checked}, {"findings", findings}, {"observations", observations}, {"coverage", coverage}, {"dnsProtectiveEntries", blocked}};
}
}
