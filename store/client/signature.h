#pragma once

#include <QByteArray>
#include <QString>
#include <QStringList>

namespace screw::store {

/// The exact bytes the store signs: "SCREWSTORE1\n<app_id>\n<version>\n<sha256>\n" (see store/server/screw_store/signing.py).
QByteArray signingMessage(const QString& appId, const QString& version, const QString& sha256);

/// Verifies a base64 Ed25519 signature with a PEM (SubjectPublicKeyInfo) key using OpenSSL EVP.
bool verifySignature(const QByteArray& publicKeyPem, const QString& appId, const QString& version, const QString& sha256, const QString& signatureB64, QString* error = nullptr);

/// "SHA256:ab:cd:..." of the DER public key, shown to the user when they decide to trust a store key. Empty if the PEM is invalid.
QString keyFingerprint(const QByteArray& publicKeyPem);

/// Trusted store keys: files *.pem in the system directory (/etc/screw/store/trusted-keys, set by the OS image) and in the user directory.
/// A key is only ever added by an explicit call (the UI asks the user after showing the fingerprint); nothing is trusted on first contact.
class TrustStore {
 public:
  TrustStore(QString systemDir, QString userDir) : system_(std::move(systemDir)), user_(std::move(userDir)) {}
  QList<QByteArray> keys() const;
  bool isTrusted(const QByteArray& pem) const;
  bool trust(const QByteArray& pem, QString* error = nullptr);  ///< Writes into the user directory (mode 0600).
  /// True if any trusted key verifies the signature.
  bool verifyWithAny(const QString& appId, const QString& version, const QString& sha256, const QString& sig, QString* error = nullptr) const;

 private:
  QString system_, user_;
};

}  // namespace screw::store
