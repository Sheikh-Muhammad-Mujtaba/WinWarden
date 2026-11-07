#include "platform/collectors.hpp"
#include <QElapsedTimer>
#include <QXmlStreamReader>
#ifdef Q_OS_WIN
#define NOMINMAX
#include <windows.h>
#include <winevt.h>
#endif
namespace zeroday {
QVariantMap collectDnsEvents(const IndicatorStore& indicators, std::atomic_bool& cancel,
                            const Progress& progress, const QStringList* fixtureXml) {
    QVariantList findings, coverage; int checked = 0, failed = 0; QString earliest;
    auto cover = [&](const QString& state, const QString& reason) { coverage.append(QVariantMap{{"check", "dns-event-log"}, {"state", state}, {"reason", reason}}); };
    auto parse = [&](const QString& xml) {
        QXmlStreamReader reader(xml); QString text, time;
        while (!reader.atEnd()) {
            reader.readNext();
            if (!reader.isStartElement()) continue;
            if (reader.name() == u"TimeCreated") time = reader.attributes().value("SystemTime").toString();
            if (reader.name() == u"Data") text += reader.readElementText() + "\n";
        }
        ++checked;
        if (reader.hasError()) { ++failed; return; }
        if (!time.isEmpty() && (earliest.isEmpty() || time < earliest)) earliest = time;
        for (const auto& match : indicators.matchText(text)) {
            if (findings.size() >= 10000) break;
            findings.append(QVariantMap{{"location", "DNS-Client/Operational @ " + time}, {"artifactTime", time},
                {"indicator", match.value}, {"tier", match.tier}, {"source", match.source}, {"confidence", match.confidence},
                {"evidence", "dns-record"}, {"verdict", "needs_review"},
                {"explanation", "Indicator occurs in a retained DNS event. This alone does not establish successful resolution or endpoint contact."}});
        }
    };
    if (fixtureXml) {
        for (const auto& xml : *fixtureXml) { if (cancel) break; parse(xml); }
        cover(cancel ? "cancelled" : failed ? "partial" : "completed", "Synthetic XML events");
    }
#ifdef Q_OS_WIN
    else {
        struct Event { EVT_HANDLE value = nullptr; ~Event() { if (value) EvtClose(value); } };
        const wchar_t* channel = L"Microsoft-Windows-DNS-Client/Operational";
        Event configuration{EvtOpenChannelConfig(nullptr, channel, 0)};
        EVT_VARIANT enabled{}; DWORD used = 0;
        if (!configuration.value || !EvtGetChannelConfigProperty(configuration.value, EvtChannelConfigEnabled, 0, sizeof(enabled), &enabled, &used))
            coverage.append(QVariantMap{{"check", "dns-log-recording"}, {"state", "partial"}, {"reason", "Cannot establish whether DNS event recording is enabled"}});
        else if (!enabled.BooleanVal) coverage.append(QVariantMap{{"check", "dns-log-recording"}, {"state", "partial"}, {"reason", "DNS recording is disabled; retained records are still checked. Logging is never enabled automatically."}});
        Event query{EvtQuery(nullptr, channel, L"*", EvtQueryChannelPath | EvtQueryReverseDirection)};
        if (!query.value) cover("failed", QString("DNS event history unavailable (Windows error %1); no historical coverage established").arg(GetLastError()));
        else {
            bool ended = false; DWORD error = ERROR_SUCCESS; QElapsedTimer deadline; deadline.start();
            while (!cancel && checked < 20000 && deadline.elapsed() < 15000) {
                EVT_HANDLE batch[32]{}; DWORD count = 0;
                if (!EvtNext(query.value, 32, batch, 100, 0, &count)) {
                    error = GetLastError(); ended = error == ERROR_NO_MORE_ITEMS; if (error == ERROR_TIMEOUT) continue; break;
                }
                for (DWORD index = 0; index < count; ++index) {
                    Event event{batch[index]};
                    if (cancel || checked >= 20000) continue;
                    DWORD bytes = 0, properties = 0;
                    EvtRender(nullptr, event.value, EvtRenderEventXml, 0, nullptr, &bytes, &properties);
                    if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || bytes > 1024 * 1024) { ++failed; continue; }
                    QVector<wchar_t> buffer(bytes / sizeof(wchar_t) + 1, L'\0');
                    if (!EvtRender(nullptr, event.value, EvtRenderEventXml, bytes, buffer.data(), &bytes, &properties)) { ++failed; continue; }
                    parse(QString::fromWCharArray(buffer.constData()));
                }
                progress(QString("DNS history: %1 retained events checked").arg(checked));
            }
            cover(cancel ? "cancelled" : !checked ? "partial" : failed || !ended || findings.size() >= 10000 ? "partial" : "completed",
                QString("%1 retained events; %2 unreadable. Oldest read: %3. Limits: 20,000 events / 15 seconds / 10,000 findings. Empty or truncated history does not clear the device.").arg(checked).arg(failed).arg(earliest.isEmpty() ? "unknown" : earliest));
        }
    }
#else
    else cover("unsupported", "Windows DNS event history is unavailable on this platform");
    Q_UNUSED(progress);
#endif
    return {{"checked", checked}, {"findings", findings}, {"coverage", coverage}, {"earliest", earliest}};
}
}
