#pragma once
#include "app/indicator_store.hpp"
#include <QVariantMap>
#include <atomic>
#include <functional>
namespace zeroday {
using Progress = std::function<void(const QString&)>;
QVariantList discoverDrives();
QVariantMap collectNetwork(const IndicatorStore&, std::atomic_bool&, const Progress&,
                           const QVariantList* fixtureRows = nullptr);
QVariantMap collectRegistry(const IndicatorStore&, std::atomic_bool&, const Progress&,
                           const QString& fixtureRoot = {});
QVariantMap collectBrowsers(const IndicatorStore&, std::atomic_bool&, const Progress&,
                           const QVariantList& fixtureProfiles = {});
QVariantMap collectHosts(const IndicatorStore&, std::atomic_bool&, const Progress&,
                         const QString& hostsFixture = {}, const QString& dnsFixture = {},
                         const QString& driverFixture = {});
QVariantMap collectDnsEvents(const IndicatorStore&, std::atomic_bool&, const Progress&,
                            const QStringList* fixtureXml = nullptr);
}
