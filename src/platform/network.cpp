#include "platform/collectors.hpp"
#include <QDateTime>
#include <QHostAddress>
#include <QHash>
#include <QTimeZone>
#include <cstring>
#ifdef Q_OS_WIN
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <iphlpapi.h>
#endif
namespace zeroday {
QVariantMap collectNetwork(const IndicatorStore& indicators, std::atomic_bool& cancel, const Progress& progress,
                           const QVariantList* fixtureRows) {
    QVariantList rows, findings, coverage;
    const auto time = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    auto cover = [&](const QString& check, const QString& state, const QString& reason) {
        coverage.append(QVariantMap{{"check", check}, {"state", state}, {"reason", reason}});
    };
    if (fixtureRows) rows = *fixtureRows;
#ifdef Q_OS_WIN
    else {
        FILETIME snapshotTime{}; GetSystemTimeAsFileTime(&snapshotTime);
        QHash<DWORD, QVariantMap> processes;
        auto processInfo = [&](DWORD pid) {
            if (processes.contains(pid)) return processes.value(pid);
            QVariantMap result{{"process", ""}, {"processStarted", ""}, {"processVisibility", "Process unavailable or permission restricted"}};
            HANDLE handle = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
            if (handle) {
                FILETIME created{}, exited{}, kernel{}, user{};
                wchar_t path[32768]{}; DWORD length = 32768;
                if (GetProcessTimes(handle, &created, &exited, &kernel, &user) && CompareFileTime(&created, &snapshotTime) <= 0 &&
                    QueryFullProcessImageNameW(handle, 0, path, &length)) {
                    ULARGE_INTEGER ticks{}; ticks.LowPart = created.dwLowDateTime; ticks.HighPart = created.dwHighDateTime;
                    result["process"] = QString::fromWCharArray(path, length);
                    result["processStarted"] = QDateTime::fromMSecsSinceEpoch(static_cast<qint64>(ticks.QuadPart / 10000) - 11644473600000LL, QTimeZone::UTC).toString(Qt::ISODateWithMs);
                    result["processVisibility"] = "Process creation time verified during snapshot; correlation is momentary";
                }
                CloseHandle(handle);
            }
            processes.insert(pid, result); return result;
        };
        auto ipv6 = [](const UCHAR* bytes, DWORD scope) {
            Q_IPV6ADDR address{}; std::memcpy(address.c, bytes, 16); QHostAddress host(address);
            if (scope) host.setScopeId(QString::number(scope)); return host.toString();
        };
        const QStringList states{"unknown", "closed", "listening", "syn_sent", "syn_received", "established",
            "fin_wait_1", "fin_wait_2", "close_wait", "closing", "last_ack", "time_wait", "delete_tcb"};
        auto add = [&](bool tcp, int family, const QString& local, DWORD localPort, const QString& remote, DWORD remotePort, DWORD state, DWORD pid) {
            if (rows.size() >= 50000) return;
            auto process = processInfo(pid);
            const auto lp = ntohs(static_cast<u_short>(localPort)), rp = ntohs(static_cast<u_short>(remotePort));
            auto endpoint = [&](const QString& host, quint16 port) { return (family == 6 ? "[" + host + "]" : host) + ":" + QString::number(port); };
            rows.append(QVariantMap{{"protocol", tcp ? "TCP" : "UDP"}, {"family", family}, {"pid", QString::number(pid)},
                {"kind", !tcp ? "bound_socket" : state == MIB_TCP_STATE_LISTEN ? "listener" : "connection"},
                {"localAddress", local}, {"localPort", lp}, {"remoteAddress", remote}, {"remotePort", rp},
                {"local", endpoint(local, lp)}, {"remote", tcp ? endpoint(remote, rp) : "No remote endpoint in UDP table"},
                {"state", tcp && state < static_cast<DWORD>(states.size()) ? states[static_cast<int>(state)] : "bound_socket"},
                {"process", process.value("process")}, {"processStarted", process.value("processStarted")},
                {"visibility", process.value("processVisibility")}, {"observed", time}});
        };
        for (const bool tcp : {true, false}) for (const auto family : {AF_INET, AF_INET6}) {
            if (cancel) break;
            const auto check = QString(tcp ? "TCP" : "UDP") + (family == AF_INET ? "v4" : "v6");
            progress("Reading passive " + check + " owner-PID table");
            DWORD bytes = 0, error = ERROR_INSUFFICIENT_BUFFER; QByteArray buffer;
            for (int attempt = 0; attempt < 4 && error == ERROR_INSUFFICIENT_BUFFER; ++attempt) {
                error = tcp ? GetExtendedTcpTable(buffer.isEmpty() ? nullptr : buffer.data(), &bytes, FALSE, family, TCP_TABLE_OWNER_PID_ALL, 0) :
                    GetExtendedUdpTable(buffer.isEmpty() ? nullptr : buffer.data(), &bytes, FALSE, family, UDP_TABLE_OWNER_PID, 0);
                if (error == ERROR_INSUFFICIENT_BUFFER) {
                    if (bytes > 16 * 1024 * 1024) break;
                    buffer.resize(bytes);
                }
            }
            if (error != NO_ERROR) { cover(check, "failed", QString("OS socket table unavailable (Windows error %1)").arg(error)); continue; }
            if (tcp && family == AF_INET) {
                const auto* table = reinterpret_cast<const MIB_TCPTABLE_OWNER_PID*>(buffer.constData());
                for (DWORD i = 0; i < table->dwNumEntries && !cancel; ++i) { const auto& r = table->table[i];
                    add(true, 4, QHostAddress(ntohl(r.dwLocalAddr)).toString(), r.dwLocalPort, QHostAddress(ntohl(r.dwRemoteAddr)).toString(), r.dwRemotePort, r.dwState, r.dwOwningPid); }
            } else if (tcp) {
                const auto* table = reinterpret_cast<const MIB_TCP6TABLE_OWNER_PID*>(buffer.constData());
                for (DWORD i = 0; i < table->dwNumEntries && !cancel; ++i) { const auto& r = table->table[i];
                    add(true, 6, ipv6(r.ucLocalAddr, r.dwLocalScopeId), r.dwLocalPort, ipv6(r.ucRemoteAddr, r.dwRemoteScopeId), r.dwRemotePort, r.dwState, r.dwOwningPid); }
            } else if (family == AF_INET) {
                const auto* table = reinterpret_cast<const MIB_UDPTABLE_OWNER_PID*>(buffer.constData());
                for (DWORD i = 0; i < table->dwNumEntries && !cancel; ++i) { const auto& r = table->table[i];
                    add(false, 4, QHostAddress(ntohl(r.dwLocalAddr)).toString(), r.dwLocalPort, {}, 0, 0, r.dwOwningPid); }
            } else {
                const auto* table = reinterpret_cast<const MIB_UDP6TABLE_OWNER_PID*>(buffer.constData());
                for (DWORD i = 0; i < table->dwNumEntries && !cancel; ++i) { const auto& r = table->table[i];
                    add(false, 6, ipv6(r.ucLocalAddr, r.dwLocalScopeId), r.dwLocalPort, {}, 0, 0, r.dwOwningPid); }
            }
            cover(check, cancel ? "cancelled" : rows.size() >= 50000 ? "partial" : "completed", "Passive snapshot; may miss short-lived connections. No request URLs, payloads or byte counts.");
        }
    }
#else
    else cover("socket-provider", "unsupported", "This build has no native socket provider for this platform");
#endif
    for (const auto& value : rows) {
        if (cancel) break;
        const auto row = value.toMap();
        const QHostAddress address(row.value("remoteAddress").toString());
        if (address.isNull() || address.isLoopback()) continue;
        for (const auto& indicator : indicators.entries()) {
            if (indicator.type != "ip" || QHostAddress(indicator.value) != address) continue;
            const auto state = row.value("state").toString();
            const auto evidence = state == "established" ? "contacted" : state == "syn_sent" || state == "syn_received" ? "attempted" : "referenced";
            findings.append(QVariantMap{{"location", "PID " + row.value("pid").toString() + " → " + row.value("remote").toString()},
                {"indicator", indicator.value}, {"tier", indicator.tier}, {"source", indicator.source}, {"evidence", evidence},
                {"confidence", indicator.confidence}, {"verdict", "needs_review"}, {"pid", row.value("pid")},
                {"explanation", "Remote endpoint matches a published IP indicator. Socket state supports this evidence grade; shared/reassigned IPs require investigation."}});
        }
    }
    if (cancel) cover("snapshot-cancel", "cancelled", "Snapshot interrupted");
    if (fixtureRows) cover("synthetic-socket-table", "completed", "Synthetic input for classification tests");
    return {{"module", "network"}, {"checked", rows.size()}, {"findings", findings}, {"observations", rows}, {"coverage", coverage}, {"observed", time}};
}
}
