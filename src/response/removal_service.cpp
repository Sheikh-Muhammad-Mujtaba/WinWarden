#include "response/removal_service.hpp"

#include "platform/local_paths.hpp"
#include "response/registry_backup.hpp"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QObject>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>
#include <cstring>
#include <memory>
#include <vector>

#ifdef Q_OS_WIN
#define NOMINMAX
#include <windows.h>
#include <shlobj.h>
#include <shobjidl.h>
#endif

namespace zeroday {
namespace {

using removal::Outcome;
using removal::Target;

constexpr int kMaxTreeDepth = 512;
constexpr qint64 kMsPerSecond = 1000;
constexpr qsizetype kRecycleChunk = 500;
constexpr int kMaxProblems = 5;

QString uid() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
QString now() { return QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs); }
std::string std8(const QString& text) { return text.toStdString(); }
QString slashes(const QString& path) { return QDir::fromNativeSeparators(path); }

struct Interruption {};

struct Db {
    QString name = uid();
    QSqlDatabase value = QSqlDatabase::addDatabase("QSQLITE", name);
    explicit Db(const QString& path) {
        value.setDatabaseName(path);
        value.setConnectOptions("QSQLITE_BUSY_TIMEOUT=5000");
        if (!value.open()) {
            const auto error = value.lastError().text();
            value = {};
            QSqlDatabase::removeDatabase(name);
            throw error;
        }
        exec("PRAGMA foreign_keys=ON");
        exec("PRAGMA synchronous=FULL");
    }
    ~Db() { value.close(); value = {}; QSqlDatabase::removeDatabase(name); }
    Db(const Db&) = delete;
    Db& operator=(const Db&) = delete;
    void exec(const QString& statement, const QVariantList& args = {}) {
        QSqlQuery q(value);
        if (!q.prepare(statement)) throw q.lastError().text();
        // A null QString would bind as SQL NULL; text columns here are NOT NULL. Use QVariant() for NULL.
        for (const auto& arg : args)
            q.addBindValue(arg.typeId() == QMetaType::QString && arg.toString().isNull() ? QVariant(QStringLiteral("")) : arg);
        if (!q.exec()) throw q.lastError().text();
    }
};

QString actionFor(removal::Plan plan) {
    switch (plan) {
    case removal::Plan::recycle: return QStringLiteral("recycle");
    case removal::Plan::delete_permanently: return QStringLiteral("permanent_delete");
    case removal::Plan::backup_then_delete: return QStringLiteral("registry_delete");
    case removal::Plan::skip_no_recycle_bin: return QStringLiteral("none");
    }
    return QStringLiteral("none");
}

RemovalResult result(Outcome outcome, const QString& reason) {
    RemovalResult r;
    r.outcome = outcome;
    r.reason = reason;
    return r;
}

#ifdef Q_OS_WIN
struct Handle {
    HANDLE value = INVALID_HANDLE_VALUE;
    explicit Handle(HANDLE handle = INVALID_HANDLE_VALUE) : value(handle) {}
    ~Handle() { close(); }
    void close() { if (value != INVALID_HANDLE_VALUE) { CloseHandle(value); value = INVALID_HANDLE_VALUE; } }
    [[nodiscard]] bool valid() const { return value != INVALID_HANDLE_VALUE; }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
};

// "\\?\C:\..." so long paths work; never used for anything but drive paths.
std::wstring longPath(const QString& path) {
    auto native = QDir::toNativeSeparators(QDir::cleanPath(slashes(path)));
    if (!native.startsWith(QStringLiteral("\\\\?\\"))) native.prepend(QStringLiteral("\\\\?\\"));
    return native.toStdWString();
}

QString finalPath(HANDLE handle) {
    std::vector<wchar_t> buffer(32768);
    const auto size = GetFinalPathNameByHandleW(handle, buffer.data(), static_cast<DWORD>(buffer.size()), FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
    if (!size || size >= buffer.size()) return {};
    auto text = QString::fromWCharArray(buffer.data(), static_cast<int>(size));
    if (text.startsWith(QStringLiteral("\\\\?\\UNC\\"))) return {};
    if (text.startsWith(QStringLiteral("\\\\?\\"))) text.remove(0, 4);
    return slashes(text);
}

bool samePath(const QString& a, const QString& b) { return removal::normalize_path(std8(a)) == removal::normalize_path(std8(b)); }

QString openProblem(DWORD error) {
    switch (error) {
    case ERROR_SHARING_VIOLATION:
    case ERROR_LOCK_VIOLATION: return QObject::tr("In use by another program; skipped, not forced");
    case ERROR_FILE_NOT_FOUND:
    case ERROR_PATH_NOT_FOUND: return QObject::tr("No longer exists");
    case ERROR_ACCESS_DENIED: return QObject::tr("Access denied (it may need administrator mode or be read-only to you)");
    default: return QObject::tr("Cannot be opened (Windows error %1)").arg(error);
    }
}

qint64 fileTimeMs(FILETIME time) {
    ULARGE_INTEGER value{};
    value.LowPart = time.dwLowDateTime;
    value.HighPart = time.dwHighDateTime;
    constexpr qint64 kTicksPerMs = 10000;
    constexpr qint64 kEpochDiffMs = 11644473600000LL;
    return static_cast<qint64>(value.QuadPart / kTicksPerMs) - kEpochDiffMs;
}

quint64 sizeOf(const BY_HANDLE_FILE_INFORMATION& info) { return (static_cast<quint64>(info.nFileSizeHigh) << 32) | info.nFileSizeLow; }

// Holds every ancestor open without FILE_SHARE_DELETE, so none can be renamed or
// replaced by a link while the item is checked and removed.
std::vector<std::unique_ptr<Handle>> lockParents(const QString& path, QString* problem) {
    std::vector<std::unique_ptr<Handle>> locks;
    const auto parent = QString::fromStdString(removal::parent_path(std8(slashes(path))));
    if (parent.size() < 3) { *problem = QObject::tr("Has no parent folder"); return {}; }
    QString current = parent.left(3);
    QStringList chain{current};
    for (const auto& part : parent.mid(3).split(u'/', Qt::SkipEmptyParts)) {
        current = current.endsWith(u'/') ? current + part : current + u'/' + part;
        chain.append(current);
    }
    for (const auto& folder : chain) {
        auto handle = std::make_unique<Handle>(CreateFileW(longPath(folder).c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                                           nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, nullptr));
        if (!handle->valid()) {
            const auto error = GetLastError();
            *problem = error == ERROR_SHARING_VIOLATION ? QObject::tr("A parent folder is being changed by another program")
                                                        : QObject::tr("A parent folder cannot be locked (%1)").arg(openProblem(error));
            return {};
        }
        BY_HANDLE_FILE_INFORMATION info{};
        if (!GetFileInformationByHandle(handle->value, &info) || (info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) ||
            !(info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || !samePath(finalPath(handle->value), folder)) {
            *problem = QObject::tr("A parent folder is a link or resolves elsewhere; refused");
            return {};
        }
        locks.push_back(std::move(handle));
    }
    return locks;
}

bool clearReadOnly(HANDLE handle) {
    FILE_BASIC_INFO basic{};
    if (!GetFileInformationByHandleEx(handle, FileBasicInfo, &basic, sizeof(basic))) return false;
    if (!(basic.FileAttributes & FILE_ATTRIBUTE_READONLY)) return true;
    basic.FileAttributes &= ~static_cast<DWORD>(FILE_ATTRIBUTE_READONLY);
    if (!basic.FileAttributes) basic.FileAttributes = FILE_ATTRIBUTE_NORMAL;
    return SetFileInformationByHandle(handle, FileBasicInfo, &basic, sizeof(basic)) != 0;
}

// Deletes the object the handle refers to (a link itself, never its target).
bool deleteByHandle(HANDLE handle) {
    FILE_DISPOSITION_INFO_EX ex{FILE_DISPOSITION_FLAG_DELETE | FILE_DISPOSITION_FLAG_POSIX_SEMANTICS | FILE_DISPOSITION_FLAG_IGNORE_READONLY_ATTRIBUTE};
    if (SetFileInformationByHandle(handle, FileDispositionInfoEx, &ex, sizeof(ex))) return true;
    const auto error = GetLastError();
    if (error != ERROR_INVALID_PARAMETER && error != ERROR_NOT_SUPPORTED && error != ERROR_INVALID_FUNCTION) return false;
    if (!clearReadOnly(handle)) return false;
    FILE_DISPOSITION_INFO classic{TRUE};
    return SetFileInformationByHandle(handle, FileDispositionInfo, &classic, sizeof(classic)) != 0;
}

bool exists(const QString& path) { return GetFileAttributesW(longPath(path).c_str()) != INVALID_FILE_ATTRIBUTES; }

// Refuses any deletion the shell would perform without the Recycle Bin.
class RecycleGuard final : public IFileOperationProgressSink {
public:
    int refused = 0;
    IFACEMETHODIMP QueryInterface(REFIID riid, void** object) override {
        if (riid == IID_IUnknown || riid == __uuidof(IFileOperationProgressSink)) {
            *object = static_cast<IFileOperationProgressSink*>(this);
            AddRef();
            return S_OK;
        }
        *object = nullptr;
        return E_NOINTERFACE;
    }
    IFACEMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&refs_); }
    IFACEMETHODIMP_(ULONG) Release() override { return InterlockedDecrement(&refs_); }  // stack object
    IFACEMETHODIMP StartOperations() override { return S_OK; }
    IFACEMETHODIMP FinishOperations(HRESULT) override { return S_OK; }
    IFACEMETHODIMP PreRenameItem(DWORD, IShellItem*, LPCWSTR) override { return S_OK; }
    IFACEMETHODIMP PostRenameItem(DWORD, IShellItem*, LPCWSTR, HRESULT, IShellItem*) override { return S_OK; }
    IFACEMETHODIMP PreMoveItem(DWORD, IShellItem*, IShellItem*, LPCWSTR) override { return S_OK; }
    IFACEMETHODIMP PostMoveItem(DWORD, IShellItem*, IShellItem*, LPCWSTR, HRESULT, IShellItem*) override { return S_OK; }
    IFACEMETHODIMP PreCopyItem(DWORD, IShellItem*, IShellItem*, LPCWSTR) override { return S_OK; }
    IFACEMETHODIMP PostCopyItem(DWORD, IShellItem*, IShellItem*, LPCWSTR, HRESULT, IShellItem*) override { return S_OK; }
    IFACEMETHODIMP PreDeleteItem(DWORD flags, IShellItem*) override {
        if (flags & TSF_DELETE_RECYCLE_IF_POSSIBLE) return S_OK;
        ++refused;  // the shell would delete permanently: refuse
        return HRESULT_FROM_WIN32(ERROR_CANCELLED);
    }
    IFACEMETHODIMP PostDeleteItem(DWORD, IShellItem*, HRESULT, IShellItem*) override { return S_OK; }
    IFACEMETHODIMP PreNewItem(DWORD, IShellItem*, LPCWSTR) override { return S_OK; }
    IFACEMETHODIMP PostNewItem(DWORD, IShellItem*, LPCWSTR, LPCWSTR, DWORD, HRESULT, IShellItem*) override { return S_OK; }
    IFACEMETHODIMP UpdateProgress(UINT, UINT) override { return S_OK; }
    IFACEMETHODIMP ResetTimer() override { return S_OK; }
    IFACEMETHODIMP PauseTimer() override { return S_OK; }
    IFACEMETHODIMP ResumeTimer() override { return S_OK; }
private:
    LONG refs_ = 1;
};

template <typename T>
struct Com {
    T* value = nullptr;
    ~Com() { if (value) value->Release(); }
};

// Moves the paths to the Recycle Bin. Returns an error text, or empty; the caller
// checks on disk which paths are gone. `refused` counts items the shell could only
// have deleted permanently (refused here, never deleted).
QString recyclePaths(const QStringList& paths, int* refused) {
    Com<IFileOperation> operation;
    auto hr = CoCreateInstance(CLSID_FileOperation, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&operation.value));
    if (FAILED(hr)) return QObject::tr("The Recycle Bin service is unavailable (0x%1)").arg(static_cast<quint32>(hr), 8, 16, QChar('0'));
    hr = operation.value->SetOperationFlags(FOF_ALLOWUNDO | FOF_NO_UI | FOFX_RECYCLEONDELETE);
    if (FAILED(hr)) return QObject::tr("Recycle Bin options were refused");
    RecycleGuard guard;
    DWORD cookie = 0;
    if (FAILED(operation.value->Advise(&guard, &cookie))) return QObject::tr("Recycle Bin safety check unavailable; nothing was moved");
    int added = 0;
    for (const auto& path : paths) {
        Com<IShellItem> item;
        const auto native = QDir::toNativeSeparators(path).toStdWString();
        if (FAILED(SHCreateItemFromParsingName(native.c_str(), nullptr, IID_PPV_ARGS(&item.value)))) continue;
        if (SUCCEEDED(operation.value->DeleteItem(item.value, nullptr))) ++added;
    }
    if (added) hr = operation.value->PerformOperations();
    operation.value->Unadvise(cookie);
    if (refused) *refused = guard.refused;
    if (!added) return QObject::tr("The shell could not open the item for the Recycle Bin");
    if (FAILED(hr) && hr != HRESULT_FROM_WIN32(ERROR_CANCELLED))
        return QObject::tr("The Recycle Bin move reported an error (0x%1)").arg(static_cast<quint32>(hr), 8, 16, QChar('0'));
    return {};
}

QString recycleOne(const QString& path) {
    int refused = 0;
    const auto error = recyclePaths({path}, &refused);
    if (!exists(path)) return {};
    if (refused) return QObject::tr("Not moved: this item cannot go to the Recycle Bin (no Recycle Bin on the drive, or it is too large). Nothing was deleted; choose permanent delete to remove it.");
    return error.isEmpty() ? QObject::tr("Not moved to the Recycle Bin; nothing was deleted") : error;
}

struct TreeWork {
    QString root;
    const std::atomic_bool* cancel = nullptr;
    bool contentsOnly = false;              // folder_contents: only matching files; folders and links stay
    const cleanup::Rule* rule = nullptr;
    qint64 nowSecs = 0;
    bool recycle = false;                   // folder_contents in Recycle Bin mode: collect paths
    QStringList recycleList;
    quint64 files = 0, bytes = 0, links = 0, failed = 0, kept = 0, inUse = 0;
    bool cancelled = false;
    QStringList problems;
    void problem(const QString& path, const QString& reason) {
        ++failed;
        if (problems.size() < kMaxProblems) problems << QDir::toNativeSeparators(path) + QStringLiteral(" — ") + reason;
    }
};

// Removes (or, for cache rules, cleans) everything below `folder`, which the caller
// holds open without FILE_SHARE_DELETE. Children are opened by name with
// FILE_FLAG_OPEN_REPARSE_POINT, so a link is removed as a link and never followed.
bool clearFolder(const QString& folder, int depth, TreeWork& work) {
    if (depth > kMaxTreeDepth) { work.problem(folder, QObject::tr("nested too deeply")); return false; }
    struct Entry { QString name; DWORD attributes; };
    std::vector<Entry> entries;
    WIN32_FIND_DATAW data{};
    const auto pattern = longPath(folder) + L"\\*";
    const HANDLE find = FindFirstFileExW(pattern.c_str(), FindExInfoBasic, &data, FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);
    if (find == INVALID_HANDLE_VALUE) {
        const auto error = GetLastError();
        if (error == ERROR_FILE_NOT_FOUND) return true;
        work.problem(folder, QObject::tr("cannot be listed (%1)").arg(openProblem(error)));
        return false;
    }
    do {
        const auto name = QString::fromWCharArray(data.cFileName);
        if (name != QStringLiteral(".") && name != QStringLiteral("..")) entries.push_back({name, data.dwFileAttributes});
    } while (FindNextFileW(find, &data));
    FindClose(find);

    bool all = true;
    for (const auto& entry : entries) {
        if (work.cancel && *work.cancel) { work.cancelled = true; return false; }
        const auto child = folder + u'/' + entry.name;
        if (!removal::strictly_inside(std8(child), std8(work.root))) { work.problem(child, QObject::tr("outside the confirmed folder")); all = false; continue; }
        const bool listedDirectory = entry.attributes & FILE_ATTRIBUTE_DIRECTORY;
        const bool listedLink = entry.attributes & FILE_ATTRIBUTE_REPARSE_POINT;
        if (work.contentsOnly && listedLink) { ++work.kept; all = false; continue; }  // cache rules never touch links
        if (work.contentsOnly && listedDirectory && !work.rule->recursive) { ++work.kept; all = false; continue; }
        // Folders are held without FILE_SHARE_DELETE so nobody can swap them while we work inside.
        const DWORD share = (listedDirectory && !listedLink) ? (FILE_SHARE_READ | FILE_SHARE_WRITE) : (FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE);
        Handle handle(CreateFileW(longPath(child).c_str(), DELETE | FILE_READ_ATTRIBUTES | FILE_WRITE_ATTRIBUTES | SYNCHRONIZE, share, nullptr,
                                  OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, nullptr));
        if (!handle.valid()) {
            const auto error = GetLastError();
            if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND) continue;
            // A cache file that an open app holds stays; that is expected, not a failure.
            if (work.contentsOnly && (error == ERROR_SHARING_VIOLATION || error == ERROR_LOCK_VIOLATION)) { ++work.inUse; all = false; continue; }
            work.problem(child, openProblem(error));
            all = false;
            continue;
        }
        BY_HANDLE_FILE_INFORMATION info{};
        if (!GetFileInformationByHandle(handle.value, &info)) { work.problem(child, QObject::tr("cannot be checked")); all = false; continue; }
        const auto final = finalPath(handle.value);
        if (final.isEmpty() || !removal::strictly_inside(std8(final), std8(work.root))) {
            work.problem(child, QObject::tr("resolves outside the confirmed folder; refused"));
            all = false;
            continue;
        }
        if (info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) {
            if (work.contentsOnly) { ++work.kept; all = false; continue; }
            if (!deleteByHandle(handle.value)) { work.problem(child, QObject::tr("link could not be removed")); all = false; continue; }
            ++work.links;  // the link itself; its target was never opened
            continue;
        }
        if (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (!clearFolder(child, depth + 1, work)) { all = false; continue; }
            if (work.contentsOnly) { ++work.kept; all = false; continue; }  // cache rules keep folders
            if (!deleteByHandle(handle.value)) { work.problem(child, QObject::tr("folder could not be removed")); all = false; }
            continue;
        }
        const auto size = sizeOf(info);
        if (work.contentsOnly) {
            const auto name = std8(entry.name);
            const auto modified = fileTimeMs(info.ftLastWriteTime) / kMsPerSecond;
            if (!cleanup::rule_matches(*work.rule, name) || !cleanup::old_enough(modified, work.nowSecs, work.rule->min_age_days) ||
                info.nNumberOfLinks != 1) {
                ++work.kept;
                continue;  // not part of the rule (recent, protected, other pattern or hard-linked): stays
            }
            if (work.recycle) {
                work.recycleList << child;
                continue;
            }
        }
        if (!deleteByHandle(handle.value)) {
            const auto error = GetLastError();
            if (work.contentsOnly && (error == ERROR_SHARING_VIOLATION || error == ERROR_LOCK_VIOLATION || error == ERROR_ACCESS_DENIED)) { ++work.inUse; all = false; continue; }
            work.problem(child, QObject::tr("could not be deleted (%1)").arg(error));
            all = false;
            continue;
        }
        ++work.files;
        if (info.nNumberOfLinks == 1) work.bytes += size;  // other names keep hard-linked content alive
    }
    return all;
}

QString revalidateFile(const RemovalTarget& item, HANDLE handle, const std::atomic_bool& cancel) {
    BY_HANDLE_FILE_INFORMATION info{};
    if (!GetFileInformationByHandle(handle, &info)) return QObject::tr("Cannot be checked");
    if (info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) return QObject::tr("Is a link or placeholder; refused");
    if (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) return QObject::tr("Is now a folder; refused");
    if (info.nNumberOfLinks != 1) return QObject::tr("Has several hard links; refused");
    if (!samePath(finalPath(handle), item.path)) return QObject::tr("Path changed or resolves through an alias; refused");
    if (sizeOf(info) != item.bytes) return QObject::tr("Size changed since it was listed");
    if (item.modifiedMs && fileTimeMs(info.ftLastWriteTime) / kMsPerSecond != item.modifiedMs / kMsPerSecond)
        return QObject::tr("Modified since it was listed");
    if (!item.sha256.isEmpty()) {
        LARGE_INTEGER zero{};
        SetFilePointerEx(handle, zero, nullptr, FILE_BEGIN);
        QCryptographicHash digest(QCryptographicHash::Sha256);
        QByteArray buffer(1024 * 1024, '\0');
        for (;;) {
            if (cancel) return QObject::tr("Cancelled before this item");
            DWORD count = 0;
            if (!ReadFile(handle, buffer.data(), static_cast<DWORD>(buffer.size()), &count, nullptr)) return QObject::tr("Cannot be read to check its content");
            if (!count) break;
            digest.addData(QByteArrayView(buffer.constData(), count));
        }
        if (QString::fromLatin1(digest.result().toHex()) != item.sha256) return QObject::tr("Content changed since it was listed");
    }
    return {};
}

// Duplicates: the kept copy must still exist, be another file, and hold identical bytes.
QString compareWithKept(const RemovalTarget& item, HANDLE candidate, const std::atomic_bool& cancel) {
    Handle kept(CreateFileW(longPath(item.keptPath).c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                            FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_SEQUENTIAL_SCAN, nullptr));
    if (!kept.valid()) return QObject::tr("The kept copy cannot be opened (%1); nothing removed").arg(openProblem(GetLastError()));
    BY_HANDLE_FILE_INFORMATION a{}, b{};
    if (!GetFileInformationByHandle(candidate, &a) || !GetFileInformationByHandle(kept.value, &b)) return QObject::tr("The kept copy cannot be checked");
    if (b.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY)) return QObject::tr("The kept copy is a link or folder; nothing removed");
    if (a.dwVolumeSerialNumber == b.dwVolumeSerialNumber && a.nFileIndexHigh == b.nFileIndexHigh && a.nFileIndexLow == b.nFileIndexLow)
        return QObject::tr("The kept copy is the same file; nothing removed");
    if (sizeOf(a) != sizeOf(b)) return QObject::tr("The kept copy's size differs; nothing removed");
    LARGE_INTEGER zero{};
    SetFilePointerEx(candidate, zero, nullptr, FILE_BEGIN);
    QByteArray x(1024 * 1024, '\0'), y(1024 * 1024, '\0');
    for (;;) {
        if (cancel) return QObject::tr("Cancelled before this item");
        DWORD nx = 0, ny = 0;
        if (!ReadFile(candidate, x.data(), static_cast<DWORD>(x.size()), &nx, nullptr) || !ReadFile(kept.value, y.data(), static_cast<DWORD>(y.size()), &ny, nullptr))
            return QObject::tr("The copies cannot be compared");
        if (nx != ny || std::memcmp(x.constData(), y.constData(), nx) != 0) return QObject::tr("The kept copy's bytes differ; nothing removed");
        if (!nx) break;
    }
    return {};
}
#endif

using Journal = std::function<void(const QString& state, const QString& reason)>;

RemovalResult removeFile(const RemovalTarget& item, removal::Mode mode, const RemovalOptions& options, std::atomic_bool& cancel,
                         const Journal& started) {
#ifdef Q_OS_WIN
    QString problem;
    auto locks = lockParents(item.path, &problem);
    if (!problem.isEmpty()) return result(Outcome::skipped, problem);
    const bool permanent = mode == removal::Mode::permanent;
    // FILE_SHARE_READ only: a file another program writes or deletes is "in use" and skipped.
    Handle handle(CreateFileW(longPath(item.path).c_str(), GENERIC_READ | FILE_READ_ATTRIBUTES | (permanent ? DELETE | FILE_WRITE_ATTRIBUTES : 0),
                              FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_SEQUENTIAL_SCAN, nullptr));
    if (!handle.valid()) return result(Outcome::skipped, openProblem(GetLastError()));
    problem = revalidateFile(item, handle.value, cancel);
    if (problem.isEmpty() && !item.keptPath.isEmpty()) problem = compareWithKept(item, handle.value, cancel);
    if (!problem.isEmpty()) return result(Outcome::skipped, problem);
    if (cancel) return result(Outcome::skipped, QObject::tr("Cancelled before this item"));
    started(QStringLiteral("started"), {});
    if (options.fault == RemovalFault::after_started) throw Interruption{};
    if (permanent) {
        if (!deleteByHandle(handle.value)) return result(Outcome::failed, QObject::tr("Could not be deleted (Windows error %1)").arg(GetLastError()));
        handle.close();
    } else {
        handle.close();
        problem = recycleOne(item.path);
        if (!problem.isEmpty()) return result(exists(item.path) ? Outcome::skipped : Outcome::failed, problem);
    }
    if (options.fault == RemovalFault::after_removed) throw Interruption{};
    if (exists(item.path)) return result(Outcome::failed, QObject::tr("Still present after removal"));
    auto done = result(Outcome::removed, permanent ? QObject::tr("Deleted permanently") : QObject::tr("Moved to the Recycle Bin"));
    done.bytes = item.bytes;
    done.files = 1;
    return done;
#else
    Q_UNUSED(item); Q_UNUSED(mode); Q_UNUSED(options); Q_UNUSED(cancel); Q_UNUSED(started);
    return result(Outcome::skipped, QObject::tr("Removal is supported only on Windows in this build"));
#endif
}

RemovalResult removeFolder(const RemovalTarget& item, removal::Mode mode, const RemovalOptions& options, std::atomic_bool& cancel,
                           const Journal& started) {
#ifdef Q_OS_WIN
    const bool contents = item.target == Target::folder_contents;
    if (contents && !item.rule) return result(Outcome::skipped, QObject::tr("No catalog rule for this folder"));
    QString problem;
    auto locks = lockParents(item.path, &problem);
    if (!problem.isEmpty()) return result(Outcome::skipped, problem);
    const bool permanent = mode == removal::Mode::permanent;
    // The folder itself is held without FILE_SHARE_DELETE while we work inside it.
    Handle root(CreateFileW(longPath(item.path).c_str(), FILE_LIST_DIRECTORY | FILE_READ_ATTRIBUTES | SYNCHRONIZE | (permanent && !contents ? DELETE : 0),
                            FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, nullptr));
    if (!root.valid()) return result(Outcome::skipped, openProblem(GetLastError()));
    BY_HANDLE_FILE_INFORMATION info{};
    if (!GetFileInformationByHandle(root.value, &info) || !(info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
        return result(Outcome::skipped, QObject::tr("Is no longer a folder"));
    if (info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) return result(Outcome::skipped, QObject::tr("Is a link or junction; refused"));
    if (!samePath(finalPath(root.value), item.path)) return result(Outcome::skipped, QObject::tr("Path changed or resolves through an alias; refused"));
    if (cancel) return result(Outcome::skipped, QObject::tr("Cancelled before this item"));
    started(QStringLiteral("started"), {});
    if (options.fault == RemovalFault::after_started) throw Interruption{};

    if (!contents && !permanent) {
        root.close();
        problem = recycleOne(item.path);
        if (options.fault == RemovalFault::after_removed) throw Interruption{};
        if (!problem.isEmpty()) return result(exists(item.path) ? Outcome::skipped : Outcome::failed, problem);
        auto done = result(Outcome::removed, QObject::tr("Folder moved to the Recycle Bin (links inside moved as links)"));
        done.bytes = item.bytes;
        done.files = item.files;
        return done;
    }
    TreeWork work;
    work.root = slashes(item.path);
    work.cancel = &cancel;
    work.contentsOnly = contents;
    work.rule = item.rule ? &*item.rule : nullptr;
    work.nowSecs = item.nowSecs;
    work.recycle = contents && !permanent;
    const bool cleared = clearFolder(work.root, 0, work);
    if (work.recycle && !work.recycleList.isEmpty()) {
        int refused = 0;
        for (qsizetype at = 0; at < work.recycleList.size(); at += kRecycleChunk) {
            if (cancel) { work.cancelled = true; break; }
            const auto chunk = work.recycleList.mid(at, kRecycleChunk);
            int chunkRefused = 0;
            const auto error = recyclePaths(chunk, &chunkRefused);
            refused += chunkRefused;
            for (const auto& path : chunk) {
                if (!exists(path)) ++work.files;
                else if (chunkRefused) work.problem(path, QObject::tr("cannot go to the Recycle Bin; not deleted"));
                else ++work.inUse;  // most often held open by a running app
            }
        }
        Q_UNUSED(refused);
    }
    if (options.fault == RemovalFault::after_removed) throw Interruption{};
    RemovalResult done;
    done.files = work.files;
    done.links = work.links;
    done.failedEntries = work.failed;
    done.keptEntries = work.kept + work.inUse;
    done.bytes = work.bytes;
    const auto details = work.problems.join(QStringLiteral("; "));
    if (contents) {
        done.outcome = work.failed || work.cancelled ? (work.files ? Outcome::partial : Outcome::failed) : Outcome::removed;
        done.reason = QObject::tr("%1 files removed%2; %3 entries kept by the rule (recent, protected, links or folders)")
                          .arg(work.files).arg(permanent ? QString() : QObject::tr(" to the Recycle Bin")).arg(work.kept);
        if (work.inUse) done.reason += QObject::tr("; %1 files in use by an open app were skipped").arg(work.inUse);
        if (work.cancelled) done.reason += QObject::tr("; cancelled part way");
        if (!details.isEmpty()) done.reason += QObject::tr("; not removed: %1").arg(details);
        return done;
    }
    if (cleared && !work.cancelled && deleteByHandle(root.value)) {
        root.close();
        if (!exists(item.path)) {
            done.outcome = Outcome::removed;
            done.reason = QObject::tr("Deleted permanently: %1 files, %2 links removed without following them").arg(work.files).arg(work.links);
            return done;
        }
    }
    done.outcome = work.files || work.links ? Outcome::partial : Outcome::failed;
    done.reason = work.cancelled ? QObject::tr("Cancelled part way; the folder was kept with what is left")
                                 : QObject::tr("%1 entries could not be removed, so the folder was kept").arg(work.failed);
    if (!details.isEmpty()) done.reason += QStringLiteral(": ") + details;
    return done;
#else
    Q_UNUSED(item); Q_UNUSED(mode); Q_UNUSED(options); Q_UNUSED(cancel); Q_UNUSED(started);
    return result(Outcome::skipped, QObject::tr("Removal is supported only on Windows in this build"));
#endif
}

RemovalResult removeRegistry(const RemovalTarget& item, const RemovalOptions& options, const Journal& started,
                             const std::function<void(const QString&, const QString&)>& backedUp) {
    const auto problem = registryKeyProblem(item.path, options.registryTestParents);
    if (!problem.isEmpty()) return result(Outcome::skipped, problem);
    const auto backup = backupRegistryKey(item.path, options.backupFolder, options.registryTestParents);
    if (!backup.error.isEmpty()) return result(Outcome::skipped, backup.error);
    backedUp(backup.file, backup.sha256);
    started(QStringLiteral("started"), {});
    if (options.fault == RemovalFault::after_started) throw Interruption{};
    const auto error = deleteRegistryKey(item.path, backup.file, backup.sha256, options.registryTestParents);
    if (options.fault == RemovalFault::after_removed) throw Interruption{};
    auto done = result(error.isEmpty() ? Outcome::removed : (registryKeyExists(item.path) ? Outcome::skipped : Outcome::failed),
                       error.isEmpty() ? QObject::tr("Deleted after a verified backup (%1 keys, %2 values); restorable").arg(backup.keys).arg(backup.values) : error);
    done.backupFile = backup.file;
    done.backupSha256 = backup.sha256;
    return done;
}

}  // namespace

QStringList defaultProtectedRoots() {
    QStringList roots;
#ifdef Q_OS_WIN
    wchar_t windows[MAX_PATH + 1]{};
    const auto length = GetWindowsDirectoryW(windows, MAX_PATH);
    if (length && length < MAX_PATH) roots << slashes(QString::fromWCharArray(windows, static_cast<int>(length)));
    for (const auto* id : {&FOLDERID_ProgramFiles, &FOLDERID_ProgramFilesX86, &FOLDERID_ProgramData}) {
        PWSTR known = nullptr;
        if (SUCCEEDED(SHGetKnownFolderPath(*id, KF_FLAG_DONT_VERIFY, nullptr, &known))) roots << slashes(QString::fromWCharArray(known));
        CoTaskMemFree(known);
    }
#endif
    return roots;
}

bool volumeHasRecycleBin(const QString& path) {
#ifdef Q_OS_WIN
    const auto root = QDir::toNativeSeparators(slashes(path).left(3));
    if (root.size() != 3 || root[1] != u':') return false;
    return GetDriveTypeW(reinterpret_cast<LPCWSTR>(root.utf16())) == DRIVE_FIXED;
#else
    Q_UNUSED(path);
    return false;
#endif
}

QString removalPathProblem(const RemovalTarget& item, const RemovalOptions& options) {
    if (item.target == Target::registry_key) return registryKeyProblem(item.path, options.registryTestParents);
    const auto path = std8(slashes(item.path));
    if (!removal::is_local_drive_path(path)) return QObject::tr("Only ordinary local drive paths can be removed");
    if (removal::is_drive_root(path)) return QObject::tr("A drive root is never removed");
    if (item.root.isEmpty() || !removal::within_root(path, std8(item.root))) return QObject::tr("Outside the confirmed folder; refused");
    if (item.target != Target::file && !removal::within_root(std8(item.root), path)) return QObject::tr("A folder item must be its own confirmed root");
    if (item.target == Target::folder_tree && item.source == removal::Source::dependency_folder &&
        !removal::is_regenerable_folder_name(removal::leaf_name(path)))
        return QObject::tr("Only catalog-defined regenerable folders (node_modules and the listed extras) are removed as a whole");
    for (const auto& never : options.neverInside)
        if (!never.isEmpty() && (removal::within_root(path, std8(never)) || removal::within_root(std8(never), path)))
            return QObject::tr("This app's own data, log or program folder is never removed here");
    for (const auto& keep : options.neverContain)
        if (!keep.isEmpty() && removal::within_root(std8(keep), path)) return QObject::tr("Would remove a protected folder; refused");
    for (const auto& root : options.protectedRoots) {
        if (root.isEmpty() || !removal::within_root(path, std8(root))) continue;
        if (!item.systemLocation || !removal::strictly_inside(path, std8(root)))
            return QObject::tr("Protected system or application location; refused");
    }
    const auto parentProblem = localPathProblem(QString::fromStdString(removal::parent_path(path)));
    if (!parentProblem.isEmpty()) return parentProblem;
    return {};
}

RemovalBatch runRemovalBatch(const RemovalOptions& options, removal::Source source, removal::Mode mode, const QList<RemovalTarget>& items,
                             std::atomic_bool& cancel, const RemovalProgress& progress) {
    RemovalBatch batch;
    batch.id = uid();
    const auto hasBin = options.hasRecycleBin ? options.hasRecycleBin : std::function<bool(const QString&)>(volumeHasRecycleBin);
    std::vector<QString> ids;
    std::vector<removal::Plan> plans;
    quint64 total = 0;
    for (const auto& item : items) {
        total += item.bytes;
        plans.push_back(removal::plan_for(item.target, mode, item.target == Target::registry_key || hasBin(item.path)));
        ids.push_back(uid());
    }
    std::unique_ptr<Db> db;
    try {
        db = std::make_unique<Db>(options.database);
        if (!db->value.transaction()) throw db->value.lastError().text();
        db->exec("INSERT INTO cleanup_batches(id,source,mode,item_count,total_bytes,state,confirmed_utc) VALUES(?,?,?,?,?,'running',?)",
                 {batch.id, QString::fromLatin1(removal::source_name(source).data()), QString::fromLatin1(removal::mode_name(mode).data()),
                  static_cast<qint64>(items.size()), static_cast<qint64>(total), now()});
        for (qsizetype i = 0; i < items.size(); ++i) {
            const auto& item = items[i];
            const auto plan = plans[static_cast<std::size_t>(i)];
            db->exec("INSERT INTO cleanup_actions(id,batch_id,position,target_kind,action,target,confirmed_root,expected_bytes,expected_modified_ms,"
                     "expected_sha256,state,reason,updated_utc) VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?)",
                     {ids[static_cast<std::size_t>(i)], batch.id, static_cast<qint64>(i), QString::fromLatin1(removal::target_name(item.target).data()),
                      actionFor(plan), item.path, item.root.isEmpty() ? QVariant() : QVariant(item.root), static_cast<qint64>(item.bytes),
                      item.modifiedMs, item.sha256.isEmpty() ? QVariant() : QVariant(item.sha256),
                      removal::runs(plan) ? QStringLiteral("pending") : QStringLiteral("skipped"),
                      removal::runs(plan) ? QString() : QObject::tr("No Recycle Bin on this drive and permanent delete was not chosen"), now()});
        }
        if (!db->value.commit()) throw db->value.lastError().text();
    } catch (const QString& error) {
        batch.error = QObject::tr("The removal journal could not be written, so nothing was touched: %1").arg(error);
        return batch;
    }
#ifdef Q_OS_WIN
    const auto com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
#endif
    try {
        for (qsizetype i = 0; i < items.size(); ++i) {
            const auto& item = items[i];
            const auto& id = ids[static_cast<std::size_t>(i)];
            const auto plan = plans[static_cast<std::size_t>(i)];
            if (progress) progress(static_cast<int>(i), static_cast<int>(items.size()), item.path);
            RemovalResult outcome;
            const auto update = [&db, &id](const QString& state, const QString& reason) {
                db->exec("UPDATE cleanup_actions SET state=?,reason=?,updated_utc=? WHERE id=?", {state, reason, now(), id});
            };
            if (!removal::runs(plan)) {
                outcome = result(Outcome::skipped, QObject::tr("No Recycle Bin on this drive and permanent delete was not chosen"));
            } else if (cancel) {
                outcome = result(Outcome::skipped, QObject::tr("Cancelled before this item"));
                update(QStringLiteral("skipped"), outcome.reason);
                batch.cancelled = true;
            } else if (!removal::source_allows(source, item.target) || item.source != source) {
                outcome = result(Outcome::skipped, QObject::tr("This page may not remove this kind of item"));
                update(QStringLiteral("skipped"), outcome.reason);
            } else {
                QString problem = removalPathProblem(item, options);
                if (problem.isEmpty() && options.recheck) problem = options.recheck(item);
                if (!problem.isEmpty()) {
                    outcome = result(Outcome::skipped, problem);
                } else if (item.target == Target::registry_key) {
                    outcome = removeRegistry(item, options, update, [&db, &id](const QString& file, const QString& sha) {
                        db->exec("UPDATE cleanup_actions SET backup_path=?,backup_sha256=?,updated_utc=? WHERE id=?", {file, sha, now(), id});
                    });
                } else if (item.target == Target::file) {
                    outcome = removeFile(item, mode, options, cancel, update);
                } else {
                    outcome = removeFolder(item, mode, options, cancel, update);
                }
                db->exec("UPDATE cleanup_actions SET state=?,reason=?,bytes_removed=?,updated_utc=? WHERE id=?",
                         {QString::fromLatin1(removal::journal_state_name(removal::journal_state_for(outcome.outcome)).data()), outcome.reason,
                          static_cast<qint64>(outcome.bytes), now(), id});
            }
            batch.tally.add(outcome.outcome, outcome.bytes);
            batch.results.append(outcome);
        }
        db->exec("UPDATE cleanup_batches SET state=?,finished_utc=? WHERE id=?",
                 {batch.cancelled ? QStringLiteral("cancelled") : QStringLiteral("completed"), now(), batch.id});
    } catch (const Interruption&) {
        batch.error = QObject::tr("Injected interruption; the journal was left for recovery");
    } catch (const QString& error) {
        batch.error = QObject::tr("The removal journal failed (%1); the batch stopped and the rest was not touched").arg(error);
    }
#ifdef Q_OS_WIN
    if (SUCCEEDED(com)) CoUninitialize();
#endif
    return batch;
}

QVariantList recoverRemovalJournal(const QString& database) {
    QVariantList rows;
    try {
        Db db(database);
        QSqlQuery query(db.value);
        if (!query.exec("SELECT id,target,state FROM cleanup_actions WHERE state IN ('pending','started')")) throw query.lastError().text();
        while (query.next()) {
            const auto state = removal::parse_journal_state(std8(query.value(2).toString())).value_or(removal::JournalState::started);
            rows.append(QVariantMap{{"id", query.value(0)}, {"target", query.value(1)},
                                    {"state", QString::fromLatin1(removal::journal_state_name(removal::recovered_state(state)).data())}});
        }
        query.finish();
        // Nothing to recover is the normal case: stay read-only so startup never contends for a write lock.
        if (rows.isEmpty() && !query.exec("SELECT 1 FROM cleanup_batches WHERE state='running' LIMIT 1")) throw query.lastError().text();
        if (rows.isEmpty() && !query.next()) return rows;
        query.finish();
        if (!db.value.transaction()) throw db.value.lastError().text();
        db.exec("UPDATE cleanup_actions SET state='interrupted',updated_utc=?,reason=? WHERE state='started'",
                {now(), QObject::tr("The app stopped while this item was being removed; check whether it still exists before acting again")});
        db.exec("UPDATE cleanup_actions SET state='skipped',updated_utc=?,reason=? WHERE state='pending'",
                {now(), QObject::tr("Not attempted: the app stopped before this item")});
        db.exec("UPDATE cleanup_batches SET state='interrupted',finished_utc=? WHERE state='running'", {now()});
        if (!db.value.commit()) throw db.value.lastError().text();
    } catch (const QString& error) {
        rows.append(QVariantMap{{"error", error}});
    }
    return rows;
}

QVariantList removalJournal(const QString& database, int limit) {
    QVariantList rows;
    try {
        Db db(database);
        QSqlQuery query(db.value);
        query.prepare("SELECT a.id,b.source,b.mode,a.target,a.state,a.reason,a.bytes_removed,a.updated_utc FROM cleanup_actions a "
                      "JOIN cleanup_batches b ON b.id=a.batch_id ORDER BY a.updated_utc DESC LIMIT ?");
        query.addBindValue(limit);
        if (!query.exec()) throw query.lastError().text();
        while (query.next())
            rows.append(QVariantMap{{"id", query.value(0)}, {"source", query.value(1)}, {"mode", query.value(2)}, {"target", query.value(3)},
                                    {"state", query.value(4)}, {"reason", query.value(5)}, {"bytes", query.value(6)}, {"updated", query.value(7)}});
    } catch (const QString& error) {
        rows.append(QVariantMap{{"state", "error"}, {"reason", error}});
    }
    return rows;
}

QVariantList registryBackups(const QString& database) {
    QVariantList rows;
    try {
        Db db(database);
        QSqlQuery query(db.value);
        if (!query.exec("SELECT id,target,state,backup_path,backup_sha256,updated_utc FROM cleanup_actions WHERE action='registry_delete' "
                        "AND state IN ('removed','interrupted') AND backup_path IS NOT NULL ORDER BY updated_utc DESC LIMIT 200"))
            throw query.lastError().text();
        while (query.next())
            rows.append(QVariantMap{{"id", query.value(0)}, {"path", query.value(1)}, {"state", query.value(2)}, {"backup", query.value(3)},
                                    {"sha256", query.value(4)}, {"updated", query.value(5)}});
    } catch (const QString&) {
        rows.clear();
    }
    return rows;
}

RemovalResult restoreRegistryAction(const RemovalOptions& options, const QString& actionId) {
    try {
        Db db(options.database);
        QSqlQuery query(db.value);
        query.prepare("SELECT target,backup_path,backup_sha256,state FROM cleanup_actions WHERE id=? AND action='registry_delete'");
        query.addBindValue(actionId);
        if (!query.exec() || !query.next()) return result(Outcome::skipped, QObject::tr("That registry backup is not in the journal"));
        const auto target = query.value(0).toString(), sha = query.value(2).toString();
        auto file = query.value(1).toString();
        // The journal stores the full path. After the v0.3.0 workspace move (ZeroDay Scanner ->
        // WinWarden) the file sits in the current backup folder under the same name; the SHA-256
        // check in restoreRegistryKey still has to pass, so a wrong file is never used.
        if (!QFileInfo::exists(file) && !options.backupFolder.isEmpty()) {
            const auto moved = QDir(options.backupFolder).filePath(QFileInfo(file).fileName());
            if (QFileInfo::exists(moved)) file = moved;
        }
        const auto state = query.value(3).toString();
        query.finish();
        if (state != QStringLiteral("removed") && state != QStringLiteral("interrupted"))
            return result(Outcome::skipped, QObject::tr("This key was already restored or never removed"));
        const auto batch = uid(), action = uid();
        db.exec("INSERT INTO cleanup_batches(id,source,mode,item_count,total_bytes,state,confirmed_utc) VALUES(?,'registry_restore','restore',1,0,'running',?)",
                {batch, now()});
        db.exec("INSERT INTO cleanup_actions(id,batch_id,position,target_kind,action,target,state,backup_path,backup_sha256,updated_utc) "
                "VALUES(?,?,0,'registry_key','registry_restore',?,'started',?,?,?)",
                {action, batch, target, file, sha, now()});
        const auto error = restoreRegistryKey(file, sha);
        db.exec("UPDATE cleanup_actions SET state=?,reason=?,updated_utc=? WHERE id=?",
                {error.isEmpty() ? QStringLiteral("restored") : QStringLiteral("failed"), error.isEmpty() ? QObject::tr("Restored from the verified backup") : error, now(), action});
        if (error.isEmpty())
            db.exec("UPDATE cleanup_actions SET state='restored',reason=?,updated_utc=? WHERE id=?", {QObject::tr("Restored from its backup"), now(), actionId});
        db.exec("UPDATE cleanup_batches SET state='completed',finished_utc=? WHERE id=?", {now(), batch});
        return result(error.isEmpty() ? Outcome::removed : Outcome::failed, error.isEmpty() ? QObject::tr("Registry key restored from its verified backup") : error);
    } catch (const QString& error) {
        return result(Outcome::failed, error);
    }
}

}  // namespace zeroday
