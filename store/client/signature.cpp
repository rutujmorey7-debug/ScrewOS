#include "signature.h"

#include <openssl/bio.h>
#include <openssl/evp.h>
#include <openssl/pem.h>

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QSaveFile>

#include <memory>

namespace screw::store {
namespace {
struct PkeyDeleter { void operator()(EVP_PKEY* p) const { EVP_PKEY_free(p); } };
struct BioDeleter { void operator()(BIO* b) const { BIO_free(b); } };
struct CtxDeleter { void operator()(EVP_MD_CTX* c) const { EVP_MD_CTX_free(c); } };
using Pkey = std::unique_ptr<EVP_PKEY, PkeyDeleter>;

Pkey loadPublic(const QByteArray& pem) {
  std::unique_ptr<BIO, BioDeleter> bio(BIO_new_mem_buf(pem.constData(), static_cast<int>(pem.size())));
  if (!bio) return nullptr;
  return Pkey(PEM_read_bio_PUBKEY(bio.get(), nullptr, nullptr, nullptr));
}
}  // namespace

QByteArray signingMessage(const QString& appId, const QString& version, const QString& sha256) {
  return QString("SCREWSTORE1\n%1\n%2\n%3\n").arg(appId, version, sha256).toUtf8();
}

bool verifySignature(const QByteArray& pem, const QString& appId, const QString& version, const QString& sha256, const QString& sigB64, QString* error) {
  auto fail = [&](const QString& m) {
    if (error) *error = m;
    return false;
  };
  const Pkey key = loadPublic(pem);
  if (!key || EVP_PKEY_id(key.get()) != EVP_PKEY_ED25519) return fail("The store key is not a valid Ed25519 public key.");
  const QByteArray sig = QByteArray::fromBase64(sigB64.toLatin1());
  if (sig.size() != 64) return fail("The package signature is malformed.");
  std::unique_ptr<EVP_MD_CTX, CtxDeleter> ctx(EVP_MD_CTX_new());
  const QByteArray msg = signingMessage(appId, version, sha256);
  if (!ctx || EVP_DigestVerifyInit(ctx.get(), nullptr, nullptr, nullptr, key.get()) != 1) return fail("Signature check could not start.");
  const int rc = EVP_DigestVerify(ctx.get(), reinterpret_cast<const unsigned char*>(sig.constData()), static_cast<size_t>(sig.size()),
                                  reinterpret_cast<const unsigned char*>(msg.constData()), static_cast<size_t>(msg.size()));
  if (rc != 1) return fail("The package signature does not match. It was not signed by a trusted store or was modified.");
  return true;
}

QString keyFingerprint(const QByteArray& pem) {
  const Pkey key = loadPublic(pem);
  if (!key) return {};
  unsigned char* der = nullptr;
  const int len = i2d_PUBKEY(key.get(), &der);
  if (len <= 0) return {};
  const QByteArray h = QCryptographicHash::hash(QByteArray(reinterpret_cast<const char*>(der), len), QCryptographicHash::Sha256).toHex(':');
  OPENSSL_free(der);
  return "SHA256:" + QString::fromLatin1(h);
}

QList<QByteArray> TrustStore::keys() const {
  QList<QByteArray> out;
  for (const QString& d : {system_, user_}) {
    for (const QFileInfo& fi : QDir(d).entryInfoList({"*.pem"}, QDir::Files)) {
      QFile f(fi.absoluteFilePath());
      if (f.size() < 8192 && f.open(QIODevice::ReadOnly)) {
        const QByteArray pem = f.readAll();
        if (!keyFingerprint(pem).isEmpty() && !out.contains(pem)) out << pem;
      }
    }
  }
  return out;
}

bool TrustStore::isTrusted(const QByteArray& pem) const {
  const QString fp = keyFingerprint(pem);
  if (fp.isEmpty()) return false;
  for (const QByteArray& k : keys()) {
    if (keyFingerprint(k) == fp) return true;
  }
  return false;
}

bool TrustStore::trust(const QByteArray& pem, QString* error) {
  const QString fp = keyFingerprint(pem);
  if (fp.isEmpty()) {
    if (error) *error = "That is not a valid public key.";
    return false;
  }
  QDir().mkpath(user_);
  QSaveFile f(user_ + "/" + QString(fp.mid(7, 16)).remove(':') + ".pem");
  if (!f.open(QIODevice::WriteOnly) || f.write(pem) != pem.size() || !f.commit()) {
    if (error) *error = "Could not save the key: " + f.errorString();
    return false;
  }
  QFile::setPermissions(f.fileName(), QFileDevice::ReadOwner | QFileDevice::WriteOwner);
  return true;
}

bool TrustStore::verifyWithAny(const QString& appId, const QString& version, const QString& sha256, const QString& sig, QString* error) const {
  const QList<QByteArray> ks = keys();
  if (ks.isEmpty()) {
    if (error) *error = "No trusted store key is installed. Open Settings > Store and trust the store's signing key first.";
    return false;
  }
  QString last;
  for (const QByteArray& k : ks) {
    if (verifySignature(k, appId, version, sha256, sig, &last)) return true;
  }
  if (error) *error = last;
  return false;
}

}  // namespace screw::store
