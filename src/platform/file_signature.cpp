#include "platform/file_signature.hpp"

#include <QDir>
#include <QStringList>

#ifdef Q_OS_WIN
#define NOMINMAX
#include <windows.h>
#include <softpub.h>
#include <wintrust.h>
#include <mscat.h>
#include <vector>
#endif

namespace zeroday {
namespace {
#ifdef Q_OS_WIN
struct FileHandle {
    HANDLE value = INVALID_HANDLE_VALUE;
    ~FileHandle() { if (value != INVALID_HANDLE_VALUE) CloseHandle(value); }
};
struct CatAdmin {
    HCATADMIN value = nullptr;
    ~CatAdmin() { if (value) CryptCATAdminReleaseContext(value, 0); }
};
struct CatInfo {
    HCATADMIN admin = nullptr;
    HCATINFO value = nullptr;
    ~CatInfo() { if (value) CryptCATAdminReleaseCatalogContext(admin, value, 0); }
};

QString signerFromState(HANDLE state) {
    auto* provider = WTHelperProvDataFromStateData(state);
    if (!provider) return {};
    auto* signer = WTHelperGetProvSignerFromChain(provider, 0, FALSE, 0);
    if (!signer) return {};
    auto* cert = WTHelperGetProvCertFromChain(signer, 0);
    if (!cert || !cert->pCert) return {};
    wchar_t name[512]{};
    const DWORD length = CertGetNameStringW(cert->pCert, CERT_NAME_SIMPLE_DISPLAY_TYPE, 0, nullptr, name, 512);
    return length > 1 ? QString::fromWCharArray(name, static_cast<int>(length - 1)) : QString{};
}

// Runs WinVerifyTrust offline and captures the signer before releasing state.
LONG verify(WINTRUST_DATA& trust, QString* signer) {
    GUID policy = WINTRUST_ACTION_GENERIC_VERIFY_V2;
    trust.cbStruct = sizeof(trust);
    trust.dwUIChoice = WTD_UI_NONE;
    trust.fdwRevocationChecks = WTD_REVOKE_NONE;
    trust.dwProvFlags = WTD_CACHE_ONLY_URL_RETRIEVAL | WTD_REVOCATION_CHECK_NONE;
    trust.dwStateAction = WTD_STATEACTION_VERIFY;
    const LONG status = WinVerifyTrust(static_cast<HWND>(INVALID_HANDLE_VALUE), &policy, &trust);
    if (status == ERROR_SUCCESS) *signer = signerFromState(trust.hWVTStateData);
    trust.dwStateAction = WTD_STATEACTION_CLOSE;
    WinVerifyTrust(static_cast<HWND>(INVALID_HANDLE_VALUE), &policy, &trust);
    return status;
}

SignatureInfo verifyCatalog(const std::wstring& path, HANDLE file) {
    SignatureInfo info;
    for (const wchar_t* algorithm : {L"SHA256", L"SHA1"}) {
        CatAdmin admin;
        if (!CryptCATAdminAcquireContext2(&admin.value, nullptr, algorithm, nullptr, 0)) continue;
        DWORD size = 0;
        CryptCATAdminCalcHashFromFileHandle2(admin.value, file, &size, nullptr, 0);
        if (!size) continue;
        std::vector<BYTE> hash(size);
        if (!CryptCATAdminCalcHashFromFileHandle2(admin.value, file, &size, hash.data(), 0)) continue;
        CatInfo catalog;
        catalog.admin = admin.value;
        catalog.value = CryptCATAdminEnumCatalogFromHash(admin.value, hash.data(), size, 0, nullptr);
        if (!catalog.value) continue;
        CATALOG_INFO catalogInfo{};
        catalogInfo.cbStruct = sizeof(catalogInfo);
        if (!CryptCATCatalogInfoFromContext(catalog.value, &catalogInfo, 0)) continue;
        QString tag;
        for (const BYTE byte : hash) tag += QStringLiteral("%1").arg(byte, 2, 16, QChar('0')).toUpper();
        const auto tagWide = tag.toStdWString();
        WINTRUST_CATALOG_INFO member{};
        member.cbStruct = sizeof(member);
        member.pcwszCatalogFilePath = catalogInfo.wszCatalogFile;
        member.pcwszMemberTag = tagWide.c_str();
        member.pcwszMemberFilePath = path.c_str();
        member.hMemberFile = file;
        member.pbCalculatedFileHash = hash.data();
        member.cbCalculatedFileHash = size;
        member.hCatAdmin = admin.value;
        WINTRUST_DATA trust{};
        trust.dwUnionChoice = WTD_CHOICE_CATALOG;
        trust.pCatalog = &member;
        QString signer;
        const LONG status = verify(trust, &signer);
        if (status == ERROR_SUCCESS) {
            info.valid = true;
            info.source = SignatureSource::catalog;
            info.signer = signer;
            info.detail = QStringLiteral("Catalog-signed%1 (offline check; revocation not checked)")
                              .arg(signer.isEmpty() ? QString{} : QStringLiteral(" by ") + signer);
            return info;
        }
    }
    return info;
}
#endif
} // namespace

SignatureInfo verifyFileSignature(const QString& path) {
    SignatureInfo info;
#ifdef Q_OS_WIN
    const auto native = QDir::toNativeSeparators(path).toStdWString();
    FileHandle file;
    file.value = CreateFileW(native.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr,
                             OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (file.value == INVALID_HANDLE_VALUE) {
        info.detail = QStringLiteral("Signature not checked: file could not be opened (Windows error %1)").arg(GetLastError());
        return info;
    }
    WINTRUST_FILE_INFO fileInfo{};
    fileInfo.cbStruct = sizeof(fileInfo);
    fileInfo.pcwszFilePath = native.c_str();
    fileInfo.hFile = file.value;
    WINTRUST_DATA trust{};
    trust.dwUnionChoice = WTD_CHOICE_FILE;
    trust.pFile = &fileInfo;
    QString signer;
    const LONG status = verify(trust, &signer);
    if (status == ERROR_SUCCESS) {
        info.valid = true;
        info.source = SignatureSource::embedded;
        info.signer = signer;
        info.detail = QStringLiteral("Embedded signature%1 (offline check; revocation not checked)")
                          .arg(signer.isEmpty() ? QString{} : QStringLiteral(" by ") + signer);
        return info;
    }
    SetFilePointer(file.value, 0, nullptr, FILE_BEGIN);
    info = verifyCatalog(native, file.value);
    if (!info.valid)
        info.detail = QStringLiteral("No valid embedded or catalog signature found offline (0x%1); not a malware verdict")
                          .arg(static_cast<quint32>(status), 8, 16, QChar('0'));
#else
    Q_UNUSED(path);
    info.detail = QStringLiteral("Signature verification is unavailable on this platform");
#endif
    return info;
}

bool isMicrosoftSigned(const SignatureInfo& info) {
    if (!info.valid) return false;
    static const QStringList kSigners{QStringLiteral("Microsoft Windows"), QStringLiteral("Microsoft Corporation"),
                                      QStringLiteral("Microsoft Windows Publisher")};
    for (const auto& name : kSigners)
        if (info.signer.compare(name, Qt::CaseInsensitive) == 0) return true;
    return false;
}

} // namespace zeroday
