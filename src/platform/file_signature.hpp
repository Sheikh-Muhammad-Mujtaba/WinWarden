#pragma once
#include <QString>

namespace zeroday {

enum class SignatureSource { none, embedded, catalog };

// Offline Authenticode result. A valid signature is evidence about the publisher,
// never proof that a file is safe. Revocation is not checked (no network).
struct SignatureInfo {
    bool valid = false;
    SignatureSource source = SignatureSource::none;
    QString signer;   // leaf certificate subject display name, when available
    QString detail;   // human-readable status for evidence text
};

// Verifies an embedded signature first, then the Windows catalog database.
SignatureInfo verifyFileSignature(const QString& path);

// True when `info` is valid and the signer is a Microsoft Windows/Corporation certificate.
bool isMicrosoftSigned(const SignatureInfo& info);

} // namespace zeroday
