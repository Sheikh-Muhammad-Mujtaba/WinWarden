#include "platform/system_profile.hpp"

#include <QDir>
#include <algorithm>
#include <QObject>
#include <QVariantMap>
#include <thread>
#include <vector>

#ifdef Q_OS_WIN
#define NOMINMAX
#include <windows.h>
#include <winioctl.h>
#include <dxgi.h>
#endif

namespace zeroday {
namespace {
#ifdef Q_OS_WIN
unsigned physicalCores() {
    DWORD length = 0;
    GetLogicalProcessorInformationEx(RelationProcessorCore, nullptr, &length);
    if (!length) return 0;
    std::vector<unsigned char> buffer(length);
    auto* info = reinterpret_cast<SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*>(buffer.data());
    if (!GetLogicalProcessorInformationEx(RelationProcessorCore, info, &length)) return 0;
    unsigned cores = 0;
    for (DWORD offset = 0; offset < length;) {
        auto* entry = reinterpret_cast<SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*>(buffer.data() + offset);
        if (entry->Relationship == RelationProcessorCore) ++cores;
        offset += entry->Size;
    }
    return cores;
}

DiskKind diskKindFor(const QString& target) {
    wchar_t volume[MAX_PATH]{};
    const auto native = QDir::toNativeSeparators(target).toStdWString();
    if (!GetVolumePathNameW(native.c_str(), volume, MAX_PATH)) return DiskKind::unknown;
    std::wstring root(volume);
    if (root.size() < 2 || root[1] != L':') return DiskKind::unknown;  // mount points and UNC: unknown
    const std::wstring device = L"\\\\.\\" + root.substr(0, 2);
    // Zero access rights are enough for this query; nothing is read from the disk.
    HANDLE handle = CreateFileW(device.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (handle == INVALID_HANDLE_VALUE) return DiskKind::unknown;
    STORAGE_PROPERTY_QUERY query{};
    query.PropertyId = StorageDeviceSeekPenaltyProperty;
    query.QueryType = PropertyStandardQuery;
    DEVICE_SEEK_PENALTY_DESCRIPTOR penalty{};
    DWORD returned = 0;
    const bool ok = DeviceIoControl(handle, IOCTL_STORAGE_QUERY_PROPERTY, &query, sizeof(query), &penalty,
                                    sizeof(penalty), &returned, nullptr);
    CloseHandle(handle);
    if (!ok || returned < sizeof(penalty)) return DiskKind::unknown;
    return penalty.IncursSeekPenalty ? DiskKind::rotational : DiskKind::solid_state;
}
#endif
} // namespace

SystemProfile detectSystemProfile(const QString& target) {
    SystemProfile profile;
    profile.logical_cores = std::max(1u, std::thread::hardware_concurrency());
    profile.physical_cores = profile.logical_cores;
#ifdef Q_OS_WIN
    if (const auto cores = physicalCores()) profile.physical_cores = cores;
    MEMORYSTATUSEX memory{};
    memory.dwLength = sizeof(memory);
    if (GlobalMemoryStatusEx(&memory)) {
        profile.total_ram_bytes = memory.ullTotalPhys;
        profile.free_ram_bytes = memory.ullAvailPhys;
    }
    SYSTEM_POWER_STATUS power{};
    if (GetSystemPowerStatus(&power)) {
        profile.on_battery = power.ACLineStatus == 0;
        profile.battery_saver = power.SystemStatusFlag == 1;
    }
    if (!target.isEmpty()) profile.target_disk = diskKindFor(target);
#else
    Q_UNUSED(target);
#endif
    return profile;
}

QVariantList detectGraphicsAdapters() {
    QVariantList adapters;
#ifdef Q_OS_WIN
    IDXGIFactory1* factory = nullptr;
    if (FAILED(CreateDXGIFactory1(__uuidof(IDXGIFactory1), reinterpret_cast<void**>(&factory))) || !factory) return adapters;
    IDXGIAdapter1* adapter = nullptr;
    for (UINT index = 0; factory->EnumAdapters1(index, &adapter) != DXGI_ERROR_NOT_FOUND; ++index) {
        DXGI_ADAPTER_DESC1 description{};
        if (SUCCEEDED(adapter->GetDesc1(&description))) {
            const bool software = description.Flags & DXGI_ADAPTER_FLAG_SOFTWARE;
            adapters.append(QVariantMap{{"name", QString::fromWCharArray(description.Description)},
                                        {"dedicatedBytes", QVariant::fromValue<qulonglong>(description.DedicatedVideoMemory)},
                                        {"software", software}});
        }
        adapter->Release();
    }
    factory->Release();
#endif
    return adapters;
}

QString diskKindLabel(DiskKind kind) {
    switch (kind) {
    case DiskKind::solid_state: return QObject::tr("Solid-state");
    case DiskKind::rotational: return QObject::tr("Spinning disk");
    case DiskKind::unknown: break;
    }
    return QObject::tr("Unknown");
}

} // namespace zeroday
