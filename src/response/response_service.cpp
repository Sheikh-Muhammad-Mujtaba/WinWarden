#include "response/response_service.hpp"
#include "platform/local_paths.hpp"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>
#include <memory>
#include <vector>
#ifdef Q_OS_WIN
#define NOMINMAX
#include <windows.h>
#include <sddl.h>
#include <aclapi.h>
#include <wincrypt.h>
#include <shlobj.h>
#endif
namespace zeroday {
namespace {
QString uid() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
QString now() { return QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs); }
struct Db {
    QString name = uid(); QSqlDatabase value = QSqlDatabase::addDatabase("QSQLITE", name);
    explicit Db(const QString& path) {
        value.setDatabaseName(path); value.setConnectOptions("QSQLITE_BUSY_TIMEOUT=5000");
        try {
            if (!value.open()) throw value.lastError().text();
            exec("PRAGMA foreign_keys=ON"); exec("PRAGMA synchronous=FULL");
        } catch (...) { value.close(); value = {}; QSqlDatabase::removeDatabase(name); throw; }
    }
    ~Db() { value.close(); value = {}; QSqlDatabase::removeDatabase(name); }
    void exec(const QString& statement, const QVariantList& args = {}) {
        QSqlQuery q(value); if (!q.prepare(statement)) throw q.lastError().text();
        for (const auto& arg : args) q.addBindValue(arg);
        if (!q.exec()) throw q.lastError().text();
    }
    QVariantMap finding(const QString& id) {
        QSqlQuery q(value);
        q.prepare("SELECT f.artifact_kind,o.observed_path,o.platform_identity,o.sha256,c.size_bytes FROM findings f JOIN file_observations o ON f.file_observation_id=o.id JOIN file_contents c ON o.sha256=c.sha256 WHERE f.id=? AND o.hash_state='complete'");
        q.addBindValue(id); if (!q.exec()) throw q.lastError().text();
        if (!q.next() || q.value(0) != "local_file") throw QString("Only a saved local-file finding with a complete hash is eligible");
        return {{"path", q.value(1)}, {"identity", q.value(2)}, {"sha256", q.value(3)}, {"size", q.value(4)}};
    }
};
struct Interruption {};
void interrupt(ResponseFault current, ResponseFault point) { if (current == point) throw Interruption{}; }
#ifdef Q_OS_WIN
struct Handle {
    HANDLE value = INVALID_HANDLE_VALUE;
    explicit Handle(HANDLE handle = INVALID_HANDLE_VALUE) : value(handle) {}
    ~Handle() { close(); }
    void close() { if (value != INVALID_HANDLE_VALUE) { CloseHandle(value); value = INVALID_HANDLE_VALUE; } }
    Handle(const Handle&) = delete; Handle& operator=(const Handle&) = delete;
};
[[noreturn]] void winError(const QString& operation) { throw operation + QString(" (Windows error %1)").arg(GetLastError()); }
LPCWSTR wide(const QString& value) { return reinterpret_cast<LPCWSTR>(value.utf16()); }
QString native(const QString& path) { return QDir::toNativeSeparators(path); }
bool under(const QString& path, const QString& root) {
    const auto p = QDir::cleanPath(QDir::fromNativeSeparators(path)).toCaseFolded();
    const auto r = QDir::cleanPath(QDir::fromNativeSeparators(root)).toCaseFolded();
    return !r.isEmpty() && (p == r || p.startsWith(r + '/'));
}
void allowedPath(const QString& path, const QString& database) {
    const auto normalized = QDir::fromNativeSeparators(path);
    if (normalized.size() < 4 || normalized.startsWith("//") || normalized[1] != ':' || normalized[2] != '/' ||
        normalized.mid(2).contains(':') || normalized.contains(QChar::Null)) throw QString("Only ordinary absolute local file paths are eligible");
    if (QFileInfo(path).fileName().endsWith('.') || QFileInfo(path).fileName().endsWith(' ')) throw QString("Ambiguous filename refused");
    QStringList protectedRoots{QCoreApplication::applicationDirPath(), QFileInfo(database).absolutePath()};
    wchar_t windows[MAX_PATH + 1]{}; const auto length = GetWindowsDirectoryW(windows, MAX_PATH);
    if (!length || length >= MAX_PATH) throw QString("Cannot establish protected Windows directory");
    protectedRoots.append(QString::fromWCharArray(windows));
    for (const auto* id : {&FOLDERID_ProgramFiles, &FOLDERID_ProgramFilesX86, &FOLDERID_ProgramData}) {
        PWSTR known = nullptr;
        if (SUCCEEDED(SHGetKnownFolderPath(*id, KF_FLAG_DONT_VERIFY, nullptr, &known))) { protectedRoots.append(QString::fromWCharArray(known)); CoTaskMemFree(known); }
        else throw QString("Cannot establish protected application directories");
    }
    for (const auto& root : protectedRoots) if (under(path, root)) throw QString("Protected system/application location refused");
    const auto parentProblem = localPathProblem(QFileInfo(path).absolutePath());
    if (!parentProblem.isEmpty()) throw parentProblem;
}
void checkHandle(HANDLE handle, const QString& path, bool directory) {
    BY_HANDLE_FILE_INFORMATION info{};
    if (!GetFileInformationByHandle(handle, &info)) winError("Cannot verify opened identity");
    if ((info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) || bool(info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != directory)
        throw QString("Reparse path or unexpected file type refused");
    wchar_t buffer[32768]{};
    const auto size = GetFinalPathNameByHandleW(handle, buffer, 32768, FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
    if (!size || size >= 32768) throw QString("Cannot verify final handle path");
    auto final = QString::fromWCharArray(buffer, size);
    if (final.startsWith("\\\\?\\")) final.remove(0, 4);
    if (QDir::cleanPath(QDir::fromNativeSeparators(final)).compare(QDir::cleanPath(QDir::fromNativeSeparators(path)), Qt::CaseInsensitive) != 0)
        throw QString("Path changed or resolved through an alias");
    if (!directory && info.nNumberOfLinks != 1) throw QString("Multiple hard links refused");
}
void checkStreams(HANDLE handle) {
    QByteArray buffer(65536, '\0');
    if (!GetFileInformationByHandleEx(handle, FileStreamInfo, buffer.data(), buffer.size()))
        throw QString("Cannot verify alternate streams; file response refused");
    DWORD offset = 0;
    for (;;) {
        const auto* stream = reinterpret_cast<const FILE_STREAM_INFO*>(buffer.constData() + offset);
        if (stream->StreamNameLength > 65536 - offset - offsetof(FILE_STREAM_INFO, StreamName))
            throw QString("Invalid stream metadata");
        const auto name = QString::fromWCharArray(stream->StreamName, stream->StreamNameLength / sizeof(wchar_t));
        if (name != "::$DATA") throw QString("File has alternate streams; response would not preserve all data");
        if (!stream->NextEntryOffset) break;
        if (stream->NextEntryOffset >= 65536 - offset) throw QString("Stream metadata exceeds bound");
        offset += stream->NextEntryOffset;
    }
}
// Hold each ancestor without FILE_SHARE_DELETE. Once acquired and checked,
// none can be renamed/replaced while the file operation is in progress.
std::vector<std::unique_ptr<Handle>> lockParents(const QString& path) {
    std::vector<std::unique_ptr<Handle>> locks;
    auto parent = QDir::fromNativeSeparators(QFileInfo(path).absolutePath());
    QString current = parent.left(3);
    QStringList paths{current};
    for (const auto& part : parent.mid(3).split('/', Qt::SkipEmptyParts)) { current = QDir(current).filePath(part); paths.append(current); }
    for (const auto& candidate : paths) {
        auto handle = std::make_unique<Handle>(CreateFileW(wide(native(candidate)), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE,
            nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, nullptr));
        if (handle->value == INVALID_HANDLE_VALUE) winError("Cannot lock parent directory");
        checkHandle(handle->value, candidate, true); locks.push_back(std::move(handle));
    }
    return locks;
}
QString identity(HANDLE handle) {
    BY_HANDLE_FILE_INFORMATION info{}; if (!GetFileInformationByHandle(handle, &info)) winError("Read identity");
    return QString("win:%1:%2:%3").arg(info.dwVolumeSerialNumber).arg(info.nFileIndexHigh).arg(info.nFileIndexLow);
}
void seekStart(HANDLE handle) { LARGE_INTEGER offset{}; if (!SetFilePointerEx(handle, offset, nullptr, FILE_BEGIN)) winError("Seek"); }
void writeBytes(HANDLE handle, const char* data, DWORD size) {
    DWORD written = 0; if (!WriteFile(handle, data, size, &written, nullptr) || written != size) winError("Durable copy write");
}
void readExact(HANDLE handle, char* data, DWORD size) {
    DWORD count = 0; if (!ReadFile(handle, data, size, &count, nullptr) || count != size) throw QString("Truncated or unreadable vault object");
}
QString hashHandle(HANDLE handle, std::atomic_bool& cancelled) {
    seekStart(handle); QCryptographicHash digest(QCryptographicHash::Sha256); QByteArray buffer(1024 * 1024, '\0');
    for (;;) {
        if (cancelled) throw QString("Cancelled before file response");
        DWORD count = 0; if (!ReadFile(handle, buffer.data(), buffer.size(), &count, nullptr)) winError("Hash read");
        if (!count) break; digest.addData(QByteArrayView(buffer.constData(), count));
    }
    return QString::fromLatin1(digest.result().toHex());
}
struct Security {
    PSECURITY_DESCRIPTOR descriptor = nullptr; QString sid; bool file_ = false;
    explicit Security(bool file) : file_(file) {
        Handle token;
        if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token.value)) winError("Read user token");
        DWORD size = 0; GetTokenInformation(token.value, TokenUser, nullptr, 0, &size);
        QByteArray buffer(size, '\0');
        if (!GetTokenInformation(token.value, TokenUser, buffer.data(), size, &size)) winError("Read user SID");
        LPWSTR string = nullptr;
        if (!ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(buffer.data())->User.Sid, &string)) winError("Format user SID");
        sid = QString::fromWCharArray(string); LocalFree(string);
        const auto sddl = QString("O:%1D:P(A;;FA;;;SY)(A;;%2;;;%1)").arg(sid, file ? "0x1f01df" : "FA");
        if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(wide(sddl), SDDL_REVISION_1, &descriptor, nullptr)) winError("Create vault security descriptor");
    }
    ~Security() { if (descriptor) LocalFree(descriptor); }
    SECURITY_ATTRIBUTES attributes() { return {sizeof(SECURITY_ATTRIBUTES), descriptor, FALSE}; }
    void verify(HANDLE handle) {
        PSECURITY_DESCRIPTOR actual = nullptr; PACL acl = nullptr; PSID owner = nullptr;
        const auto error = GetSecurityInfo(handle, SE_FILE_OBJECT, OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION, &owner, nullptr, &acl, nullptr, &actual);
        if (error != ERROR_SUCCESS || !actual || !acl) { if (actual) LocalFree(actual); throw QString("Vault ACL unavailable"); }
        bool valid = true; LPWSTR ownerText = nullptr;
        if (!ConvertSidToStringSidW(owner, &ownerText)) valid = false;
        else { valid = QString::fromWCharArray(ownerText) == sid; LocalFree(ownerText); }
        SECURITY_DESCRIPTOR_CONTROL control{}; DWORD revision = 0;
        if (!GetSecurityDescriptorControl(actual, &control, &revision) || !(control & SE_DACL_PROTECTED)) valid = false;
        for (DWORD i = 0; i < acl->AceCount && valid; ++i) {
            void* raw = nullptr;
            if (!GetAce(acl, i, &raw)) { valid = false; break; }
            const auto* ace = static_cast<ACCESS_ALLOWED_ACE*>(raw);
            if (ace->Header.AceType != ACCESS_ALLOWED_ACE_TYPE) { valid = false; break; }
            LPWSTR principal = nullptr;
            if (!ConvertSidToStringSidW(const_cast<DWORD*>(&ace->SidStart), &principal)) { valid = false; break; }
            const auto who = QString::fromWCharArray(principal); LocalFree(principal);
            if (who != sid && who != "S-1-5-18") valid = false;
            if (file_ && who == sid && (ace->Mask & FILE_EXECUTE)) valid = false;
        }
        LocalFree(actual); if (!valid) throw QString("Vault permissions/owner are not restricted to this user and SYSTEM");
    }
};
QString ensureVault(const QString& database) {
    const auto root = QFileInfo(database).absolutePath() + "/quarantine";
    const auto parentProblem = localPathProblem(QFileInfo(root).absolutePath());
    if (!parentProblem.isEmpty()) throw parentProblem;
    auto locks = lockParents(root);
    Security security(false); auto attributes = security.attributes();
    if (!CreateDirectoryW(wide(native(root)), &attributes) && GetLastError() != ERROR_ALREADY_EXISTS) winError("Create restricted vault");
    Handle directory(CreateFileW(wide(native(root)), READ_CONTROL | FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE,
        nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, nullptr));
    if (directory.value == INVALID_HANDLE_VALUE) winError("Open vault");
    checkHandle(directory.value, root, true); security.verify(directory.value); return root;
}
void encryptCopy(HANDLE source, HANDLE target, std::atomic_bool& cancelled, ResponseFault fault) {
    seekStart(source); writeBytes(target, "ZDSQV1\r\n", 8);
    QByteArray bytes(1024 * 1024, '\0');
    for (;;) {
        if (cancelled) throw QString("Copy cancelled; original preserved");
        DWORD count = 0; if (!ReadFile(source, bytes.data(), bytes.size(), &count, nullptr)) winError("Copy source read");
        if (!count) break;
        if (fault == ResponseFault::copy_write) throw QString("Injected copy write failure");
        DATA_BLOB in{count, reinterpret_cast<BYTE*>(bytes.data())}, out{};
        if (!CryptProtectData(&in, L"ZeroDay Scanner quarantine v1", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) winError("Protect quarantine bytes");
        try { writeBytes(target, reinterpret_cast<const char*>(&out.cbData), sizeof(DWORD)); writeBytes(target, reinterpret_cast<const char*>(out.pbData), out.cbData); }
        catch (...) { LocalFree(out.pbData); throw; }
        LocalFree(out.pbData);
    }
    const DWORD end = 0; writeBytes(target, reinterpret_cast<const char*>(&end), sizeof(DWORD));
    if (fault == ResponseFault::copy_corrupt) { seekStart(target); writeBytes(target, "DAMAGED!", 8); }
    if (!FlushFileBuffers(target)) winError("Flush quarantine copy");
}
QString decryptCopy(HANDLE source, HANDLE target, quint64 expectedSize, std::atomic_bool& cancelled, ResponseFault fault = ResponseFault::none) {
    seekStart(source); char magic[8]{}; readExact(source, magic, 8);
    if (QByteArray(magic, 8) != "ZDSQV1\r\n") throw QString("Vault header is invalid");
    QCryptographicHash digest(QCryptographicHash::Sha256); quint64 total = 0;
    for (;;) {
        if (cancelled) throw QString("Cancelled; vault preserved");
        DWORD size = 0; readExact(source, reinterpret_cast<char*>(&size), sizeof(DWORD));
        if (!size) break;
        if (size > 2 * 1024 * 1024) throw QString("Vault block exceeds bound");
        QByteArray encrypted(size, '\0'); readExact(source, encrypted.data(), size);
        DATA_BLOB in{size, reinterpret_cast<BYTE*>(encrypted.data())}, out{};
        if (!CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) winError("Verify quarantine bytes");
        try {
            total += out.cbData;
            if (out.cbData > 1024 * 1024 || !out.cbData || total > expectedSize) throw QString("Vault plaintext size mismatch");
            digest.addData(QByteArrayView(reinterpret_cast<const char*>(out.pbData), out.cbData));
            if (target != INVALID_HANDLE_VALUE) {
                if (fault == ResponseFault::restore_write) throw QString("Injected restore write failure");
                writeBytes(target, reinterpret_cast<const char*>(out.pbData), out.cbData);
            }
        } catch (...) { SecureZeroMemory(out.pbData, out.cbData); LocalFree(out.pbData); throw; }
        SecureZeroMemory(out.pbData, out.cbData); LocalFree(out.pbData);
    }
    char trailing{}; DWORD count = 0;
    if (!ReadFile(source, &trailing, 1, &count, nullptr) || count || total != expectedSize) throw QString("Vault length/terminator mismatch");
    return QString::fromLatin1(digest.result().toHex());
}
void removeHandle(HANDLE handle) {
    FILE_DISPOSITION_INFO disposition{TRUE};
    if (!SetFileInformationByHandle(handle, FileDispositionInfo, &disposition, sizeof(disposition))) winError("Remove selected file");
}
#endif
}

QVariantMap performResponse(const QString& database, const QString& action, const QString& finding,
    const QString& confirmedPath, const QString& confirmedHash, const QString& destination,
    std::atomic_bool& cancelled, ResponseFault fault) {
    QString journal, entry; bool copyVerified = false, removed = false;
    try {
#ifdef Q_OS_WIN
        Db db(database); const auto record = db.finding(finding);
        const auto path = record.value("path").toString(), expected = record.value("sha256").toString();
        if (action != "quarantine" && action != "permanent_delete" && action != "restore") throw QString("Unsupported response action");
        journal = uid();
        db.exec("INSERT INTO action_journal(id,finding_id,action,expected_sha256,expected_identity,state,requested_utc,updated_utc,confirmed_utc,detail) VALUES(?,?,?,?,?,'prepared',?,?,?,?)",
            {journal, finding, action, expected, record.value("identity"), now(), now(), now(), destination.isNull() ? QStringLiteral("") : destination});
        interrupt(fault, ResponseFault::after_prepare);
        if (confirmedPath != path || confirmedHash != expected) throw QString("Confirmation does not match saved path and SHA-256");
        allowedPath(action == "restore" ? destination : path, database);
        auto parents = lockParents(action == "restore" ? destination : path);
        const auto vault = ensureVault(database);
        auto vaultParents = lockParents(vault + "/object");
        if (action == "restore") {
            QSqlQuery query(db.value);
            query.prepare("SELECT q.id,q.vault_object_id FROM quarantine_entries q JOIN action_journal a ON a.id=q.action_id WHERE a.finding_id=? AND q.state IN ('stored','recovery_required') ORDER BY q.created_utc DESC LIMIT 1");
            query.addBindValue(finding);
            if (!query.exec() || !query.next()) throw QString("No restorable quarantine entry for this finding");
            entry = query.value(0).toString(); const auto object = query.value(1).toString(); query.finish();
            if (!QRegularExpression("^[0-9a-f-]{36}$").match(object).hasMatch()) throw QString("Invalid vault object identifier");
            const auto objectPath = vault + "/" + object + ".zqv";
            Handle source(CreateFileW(wide(native(objectPath)), GENERIC_READ | READ_CONTROL, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
            if (source.value == INVALID_HANDLE_VALUE) winError("Open vault object");
            checkHandle(source.value, objectPath, false); Security security(true); security.verify(source.value);
            if (decryptCopy(source.value, INVALID_HANDLE_VALUE, record.value("size").toULongLong(), cancelled) != expected) throw QString("Vault hash verification failed");
            auto attributes = security.attributes();
            Handle target(CreateFileW(wide(native(destination)), GENERIC_READ | GENERIC_WRITE | DELETE, 0, &attributes, CREATE_NEW, FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
            if (target.value == INVALID_HANDLE_VALUE) winError("Create restore destination (existing files are never overwritten)");
            try {
                checkHandle(target.value, destination, false);
                if (decryptCopy(source.value, target.value, record.value("size").toULongLong(), cancelled, fault) != expected) throw QString("Restore hash mismatch");
                if (!FlushFileBuffers(target.value)) winError("Flush restored content");
                if (hashHandle(target.value, cancelled) != expected) throw QString("Restored file verification failed");
            } catch (...) { removeHandle(target.value); throw; }
            copyVerified = true; // A verified destination survives even if final journal writes fail.
            db.exec("UPDATE quarantine_entries SET state='restored',updated_utc=? WHERE id=?", {now(), entry});
            db.exec("UPDATE action_journal SET state='completed',updated_utc=?,detail=? WHERE id=?", {now(), "Verified restore to " + destination + "; encrypted vault copy retained", journal});
            return {{"ok", true}, {"message", "Restored verified content. Encrypted vault copy retained."}, {"journal", journal}};
        }
        const auto problem = localPathProblem(path); if (!problem.isEmpty()) throw problem;
        Handle source(CreateFileW(wide(native(path)), GENERIC_READ | DELETE, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
        if (source.value == INVALID_HANDLE_VALUE) winError("Open selected file exclusively for response");
        checkHandle(source.value, path, false);
        checkStreams(source.value);
        if (fault == ResponseFault::rename_attempt) {
            const auto parentPath = QFileInfo(path).absolutePath();
            if (MoveFileW(wide(native(parentPath)), wide(native(parentPath + "-moved")))) throw QString("Ancestor lock failed to prevent rename");
            if (MoveFileW(wide(native(path)), wide(native(path + ".moved")))) throw QString("Source handle failed to prevent rename");
        }
        if (identity(source.value) != record.value("identity")) throw QString("File identity changed since scan");
        if (hashHandle(source.value, cancelled) != expected) throw QString("File contents changed since scan");
        if (action == "quarantine") {
            entry = uid(); const auto object = uid(), objectPath = vault + "/" + object + ".zqv";
            BY_HANDLE_FILE_INFORMATION info{}; if (!GetFileInformationByHandle(source.value, &info)) winError("Record source metadata");
            auto ticks = [](FILETIME value) { return (static_cast<quint64>(value.dwHighDateTime) << 32) | value.dwLowDateTime; };
            db.exec("INSERT INTO quarantine_entries(id,action_id,sha256,vault_object_id,original_path,original_identity,metadata_json,state,created_utc,updated_utc) VALUES(?,?,?,?,?,?,?,'pending',?,?)",
                {entry, journal, expected, object, path, record.value("identity"), QString::fromUtf8(QJsonDocument::fromVariant(QVariantMap{{"size", record.value("size")}, {"format", "DPAPI-user-v1"},
                    {"attributes", static_cast<quint32>(info.dwFileAttributes)}, {"createdFileTime", QString::number(ticks(info.ftCreationTime))}, {"modifiedFileTime", QString::number(ticks(info.ftLastWriteTime))},
                    {"restorePermissions", "restricted current-user and SYSTEM; execute permission withheld"}}).toJson(QJsonDocument::Compact)), now(), now()});
            Security security(true); auto attributes = security.attributes();
            Handle target(CreateFileW(wide(native(objectPath)), GENERIC_READ | GENERIC_WRITE | READ_CONTROL, 0, &attributes, CREATE_NEW, FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
            if (target.value == INVALID_HANDLE_VALUE) winError("Create quarantine object");
            checkHandle(target.value, objectPath, false); security.verify(target.value);
            encryptCopy(source.value, target.value, cancelled, fault);
            if (decryptCopy(target.value, INVALID_HANDLE_VALUE, record.value("size").toULongLong(), cancelled) != expected) throw QString("Quarantine copy failed hash verification");
            copyVerified = true;
            if (fault == ResponseFault::database_commit) throw QString("Injected journal commit failure; original preserved");
            db.exec("UPDATE action_journal SET state='copy_verified',updated_utc=? WHERE id=?", {now(), journal});
            interrupt(fault, ResponseFault::after_copy);
        }
        if (cancelled) throw QString("Cancelled before source removal");
        checkHandle(source.value, path, false);
        checkStreams(source.value);
        if (hashHandle(source.value, cancelled) != expected) throw QString("File changed before final removal; original preserved");
        removeHandle(source.value); source.close(); removed = true;
        interrupt(fault, ResponseFault::after_source_removed);
        db.exec("UPDATE action_journal SET state='source_removed',updated_utc=? WHERE id=?", {now(), journal});
        if (!entry.isEmpty()) db.exec("UPDATE quarantine_entries SET state='stored',updated_utc=? WHERE id=?", {now(), entry});
        db.exec("UPDATE action_journal SET state='completed',updated_utc=?,detail=? WHERE id=?", {now(), action == "quarantine" ? "Verified encrypted copy stored; original entry removed" : "Selected file entry deleted; secure erasure is not promised", journal});
        return {{"ok", true}, {"message", action == "quarantine" ? "File quarantined with verified recovery copy" : "File permanently deleted (not secure erasure)"}, {"journal", journal}};
#else
        Q_UNUSED(database); Q_UNUSED(action); Q_UNUSED(finding); Q_UNUSED(confirmedPath); Q_UNUSED(confirmedHash);
        Q_UNUSED(destination); Q_UNUSED(cancelled); Q_UNUSED(fault);
        throw QString("File response is supported only on Windows in this build");
#endif
    } catch (const Interruption&) {
        return {{"ok", false}, {"message", "Injected interruption; journal left for restart recovery"}, {"journal", journal}};
    } catch (const QString& error) {
        if (!journal.isEmpty()) try {
            Db db(database);
            db.exec("UPDATE action_journal SET state=?,updated_utc=?,detail=? WHERE id=?", {copyVerified || removed ? "recovery_required" : "failed", now(), action + " destination=" + destination + ": " + error, journal});
            if (!entry.isEmpty()) db.exec("UPDATE quarantine_entries SET state='recovery_required',updated_utc=? WHERE id=?", {now(), entry});
        } catch (...) {}
        return {{"ok", false}, {"message", error}, {"journal", journal}};
    }
}

QVariantMap deleteVaultCopy(const QString& database, const QString& entryId, const QString& confirmedPath,
    const QString& confirmedHash, std::atomic_bool& cancelled, ResponseFault fault) {
    QString journal; bool removed = false;
    try {
#ifdef Q_OS_WIN
        Db db(database); QSqlQuery query(db.value);
        query.prepare("SELECT q.original_path,q.sha256,q.vault_object_id,a.finding_id,q.state FROM quarantine_entries q JOIN action_journal a ON a.id=q.action_id WHERE q.id=?");
        query.addBindValue(entryId);
        if (!query.exec() || !query.next()) throw QString("Selected vault record is unavailable");
        const auto path = query.value(0).toString(), expected = query.value(1).toString(), object = query.value(2).toString(), finding = query.value(3).toString();
        const auto state = query.value(4).toString(); query.finish();
        if (state != "stored" && state != "restored") throw QString("Only verified stored or restored vault copies can be deleted");
        if (path != confirmedPath || expected != confirmedHash) throw QString("Confirmation differs from the selected vault record");
        if (!QRegularExpression("^[0-9a-f-]{36}$").match(object).hasMatch()) throw QString("Invalid vault object identifier");
        const auto record = db.finding(finding);
        const auto vault = ensureVault(database), objectPath = vault + "/" + object + ".zqv";
        auto parents = lockParents(objectPath);
        Handle source(CreateFileW(wide(native(objectPath)), GENERIC_READ | READ_CONTROL | DELETE, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
        if (source.value == INVALID_HANDLE_VALUE) winError("Open selected vault copy");
        checkHandle(source.value, objectPath, false); checkStreams(source.value);
        Security security(true); security.verify(source.value);
        if (decryptCopy(source.value, INVALID_HANDLE_VALUE, record.value("size").toULongLong(), cancelled) != expected)
            throw QString("Vault content verification failed; copy preserved");
        journal = uid();
        db.exec("INSERT INTO action_journal(id,finding_id,action,expected_sha256,expected_identity,state,requested_utc,updated_utc,confirmed_utc,detail) VALUES(?,?,'permanent_delete',?,?,'prepared',?,?,?,?)",
            {journal, finding, expected, identity(source.value), now(), now(), now(), "Delete vault copy " + entryId + "; original path is not touched"});
        interrupt(fault, ResponseFault::after_prepare);
        if (cancelled) throw QString("Cancelled; vault copy preserved");
        checkHandle(source.value, objectPath, false); checkStreams(source.value);
        removeHandle(source.value); source.close(); removed = true;
        interrupt(fault, ResponseFault::after_source_removed);
        if (!db.value.transaction()) throw db.value.lastError().text();
        db.exec("UPDATE quarantine_entries SET state='deleted',updated_utc=? WHERE id=?", {now(), entryId});
        db.exec("UPDATE action_journal SET state='completed',updated_utc=?,detail=? WHERE id=?", {now(), "Encrypted vault copy " + entryId + " permanently deleted; original/restored files unchanged", journal});
        if (!db.value.commit()) throw db.value.lastError().text();
        return {{"ok", true}, {"message", "Encrypted vault copy permanently deleted. Original and restored files were not changed."}};
#else
        Q_UNUSED(database); Q_UNUSED(entryId); Q_UNUSED(confirmedPath); Q_UNUSED(confirmedHash); Q_UNUSED(cancelled); Q_UNUSED(fault);
        throw QString("Vault deletion is supported only on Windows");
#endif
    } catch (const Interruption&) {
        return {{"ok", false}, {"message", "Injected vault deletion interruption; journal requires review"}};
    } catch (const QString& error) {
        if (!journal.isEmpty()) try {
            Db db(database);
            db.exec("UPDATE action_journal SET state=?,updated_utc=?,detail=? WHERE id=?", {removed ? "recovery_required" : "failed", now(), "Vault copy " + entryId + ": " + error, journal});
            if (removed) db.exec("UPDATE quarantine_entries SET state='recovery_required',updated_utc=? WHERE id=?", {now(), entryId});
        } catch (...) {}
        return {{"ok", false}, {"message", error}};
    }
}

QVariantList quarantineEntries(const QString& database) {
    QVariantList rows;
    try {
        Db db(database); QSqlQuery query(db.value);
        if (!query.exec("SELECT q.id,a.finding_id,q.original_path,q.sha256,q.state,q.created_utc,a.detail FROM quarantine_entries q JOIN action_journal a ON q.action_id=a.id ORDER BY q.created_utc DESC LIMIT 1000")) throw query.lastError().text();
        while (query.next()) rows.append(QVariantMap{{"id", query.value(0)}, {"findingId", query.value(1)}, {"path", query.value(2)}, {"sha256", query.value(3)}, {"state", query.value(4)}, {"created", query.value(5)}, {"detail", query.value(6)}});
    } catch (const QString& error) { rows.append(QVariantMap{{"state", "error"}, {"detail", error}}); }
    return rows;
}
QVariantList recoverResponses(const QString& database) {
    QVariantList results;
    try {
        Db db(database); QSqlQuery query(db.value);
        if (!query.exec("SELECT id,action,state,detail FROM action_journal WHERE state NOT IN ('completed','failed')")) throw query.lastError().text();
        QVariantList pending;
        while (query.next()) pending.append(QVariantMap{{"id", query.value(0)}, {"action", query.value(1)}, {"state", query.value(2)}, {"detail", query.value(3)}});
        query.finish();
        for (const auto& item : pending) {
            const auto row = item.toMap(); const auto id = row.value("id").toString();
            // Recovery never automatically deletes/restores a user file. Any
            // complete vault copy can be verified again by explicit Restore.
            const QString message = "Interrupted " + row.value("action").toString() + " at " + row.value("state").toString() + ". Surviving originals/copies preserved; review before restoring.";
            db.exec("UPDATE action_journal SET state='recovery_required',updated_utc=?,detail=? WHERE id=?", {now(), message, id});
            db.exec("UPDATE quarantine_entries SET state='recovery_required',updated_utc=? WHERE action_id=?", {now(), id});
            // Vault-copy deletion has its own journal record; link it by the
            // immutable selected entry id recorded before removal, never by path.
            const auto vaultDelete = QRegularExpression("^Delete vault copy ([0-9a-f-]{36});").match(row.value("detail").toString());
            if (row.value("action") == "permanent_delete" && vaultDelete.hasMatch())
                db.exec("UPDATE quarantine_entries SET state='recovery_required',updated_utc=? WHERE id=?", {now(), vaultDelete.captured(1)});

            results.append(QVariantMap{{"id", id}, {"message", message}});
        }
    } catch (const QString& error) { results.append(QVariantMap{{"error", error}}); }
    return results;
}
}
