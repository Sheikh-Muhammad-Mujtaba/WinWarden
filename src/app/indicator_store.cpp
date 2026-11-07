// Boundary rules adapted from Zero Breach v0.1.8 (Apache-2.0).
// Copyright 2026 archivegenocide.com. See third_party/zero-breach/{LICENSE,NOTICE}.
#include "app/indicator_store.hpp"
#include <QFile>
#include <QHostAddress>
#include <QRegularExpression>
#include <QSet>

namespace zeroday {
bool IndicatorStore::load(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) { error_ = file.errorString(); return false; }
    if (file.size() > 4 * 1024 * 1024) { error_ = "Indicator file exceeds 4 MiB"; return false; }
    return parse(file.readAll());
}
bool IndicatorStore::parse(const QByteArray& bytes) {
    indicators_.clear(); hashes_.clear(); error_.clear(); as_of_.clear();
    const QSet<QString> tiers{"cc", "validator", "delivery", "historical", "sample", "vuln-driver", "candiru", "candiru-ip"};
    const QRegularExpression hash("^[a-f0-9]{64}$"), domain("^(?:[a-z0-9](?:[a-z0-9-]*[a-z0-9])?\\.)+[a-z]{2,63}$");
    QSet<QString> seen;
    int lineNumber = 0;
    for (const auto& raw : QString::fromUtf8(bytes).split(u'\n')) {
        ++lineNumber;
        const auto line = raw.trimmed();
        if (line.startsWith("# as-of:")) as_of_ = line.mid(8).trimmed();
        if (line.isEmpty() || line.startsWith(u'#')) continue;
        const auto fields = line.split(u'\t');
        auto fail = [&] { error_ = QString("Invalid or conflicting indicator at line %1").arg(lineNumber); indicators_.clear(); hashes_.clear(); return false; };
        if (fields.size() != 4) return fail();
        Indicator item{fields[0].trimmed().toLower(), fields[1].trimmed(), fields[2].trimmed(), fields[3].trimmed(), {}};
        if (!tiers.contains(item.tier) || (item.confidence != "primary" && item.confidence != "secondary") || item.source.isEmpty()) return fail();
        QHostAddress ip;
        if (hash.match(item.value).hasMatch()) item.type = "sha256";
        else if (ip.setAddress(item.value)) item.type = "ip";
        else if (item.value.size() <= 253 && domain.match(item.value).hasMatch()) item.type = "domain";
        else return fail();
        if ((item.tier == "sample" || item.tier == "vuln-driver") && item.type != "sha256") return fail();
        if (seen.contains(item.value)) return fail();
        seen.insert(item.value);
        if (item.type == "sha256") hashes_.insert(item.value, indicators_.size());
        indicators_.append(item);
    }
    if (indicators_.isEmpty()) { error_ = "Indicator set is empty"; return false; }
    return true;
}
const Indicator* IndicatorStore::matchHash(const QString& hash) const {
    auto at = hashes_.constFind(hash.toLower());
    return at == hashes_.cend() ? nullptr : &indicators_[at.value()];
}
QVector<Indicator> IndicatorStore::matchText(const QString& text) const {
    const auto hay = text.toLower();
    QVector<Indicator> matches;
    const QString label = "abcdefghijklmnopqrstuvwxyz0123456789-";
    for (const auto& item : indicators_) {
        if (item.type == "sha256") continue;
        const bool ipv6 = item.type == "ip" && item.value.contains(u':');
        const QString left = item.type == "domain" ? label + "_" : ipv6 ? "0123456789abcdef:." : "0123456789.";
        const QString right = item.type == "domain" ? label + "_" : ipv6 ? "0123456789abcdef:" : "0123456789";
        const QString continuation = item.type == "domain" ? label : ipv6 ? "0123456789abcdef" : "0123456789";
        qsizetype position = -1;
        while ((position = hay.indexOf(item.value, position + 1)) >= 0) {
            const auto end = position + item.value.size();
            if (position > 0 && left.contains(hay[position - 1])) continue;
            if (end < hay.size() && right.contains(hay[end])) continue;
            if (end + 1 < hay.size() && hay[end] == u'.' && continuation.contains(hay[end + 1])) continue;
            matches.append(item); break;
        }
    }
    return matches;
}
}
