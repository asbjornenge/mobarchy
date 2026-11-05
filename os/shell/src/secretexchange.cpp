#include "secretexchange.h"

#include <QCryptographicHash>
#include <QMessageAuthenticationCode>
#include <QStringList>

#include <memory>

#include <openssl/bn.h>
#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/rand.h>

namespace {

const int KeyLength = 16;
const int IvLength = 16;
const auto Header = QStringLiteral("[sx-aes-1]\n");

struct BnDeleter { void operator()(BIGNUM *b) const { BN_clear_free(b); } };
struct CtxDeleter { void operator()(BN_CTX *c) const { BN_CTX_free(c); } };
struct CipherDeleter { void operator()(EVP_CIPHER_CTX *c) const { EVP_CIPHER_CTX_free(c); } };
using Bn = std::unique_ptr<BIGNUM, BnDeleter>;

Bn fromBytes(const QByteArray &bytes)
{
    return Bn(BN_bin2bn(reinterpret_cast<const unsigned char *>(bytes.constData()), int(bytes.size()), nullptr));
}

// RFC 3526's 1536-bit group; the generator is 2
Bn prime()
{
    BIGNUM *p = BN_get_rfc3526_prime_1536(nullptr);
    return Bn(p);
}

QByteArray toBytes(const BIGNUM *n, int width = 0)
{
    QByteArray out(qMax(width, BN_num_bytes(n)), Qt::Uninitialized);
    BN_bn2binpad(n, reinterpret_cast<unsigned char *>(out.data()), int(out.size()));
    return out;
}

void wipe(QByteArray &bytes)
{
    if (!bytes.isEmpty())
        OPENSSL_cleanse(bytes.data(), size_t(bytes.size()));
    bytes.clear();
}

// A value of the key file's one section ("" if there is none)
QByteArray field(const QString &exchange, const QString &name)
{
    const QString start = name + u'=';
    const QStringList lines = exchange.split(u'\n');
    for (const QString &line : lines)
        if (line.startsWith(start))
            return QByteArray::fromBase64(line.mid(start.size()).trimmed().toLatin1());
    return {};
}

}  // namespace

SecretExchange::SecretExchange()
{
    const Bn p = prime();
    m_private = QByteArray(BN_num_bytes(p.get()), Qt::Uninitialized);
    RAND_bytes(reinterpret_cast<unsigned char *>(m_private.data()), int(m_private.size()));
    const Bn x = fromBytes(m_private);
    const Bn g(BN_new());
    BN_set_word(g.get(), 2);
    const Bn y(BN_new());
    const std::unique_ptr<BN_CTX, CtxDeleter> ctx(BN_CTX_new());
    BN_mod_exp(y.get(), g.get(), x.get(), p.get(), ctx.get());
    m_public = toBytes(y.get());
}

SecretExchange::~SecretExchange()
{
    wipe(m_private);
    wipe(m_key);
    wipe(m_received);
}

QString SecretExchange::begin() const
{
    return Header + QStringLiteral("public=") + QString::fromLatin1(m_public.toBase64()) + u'\n';
}

QByteArray SecretExchange::hkdfSha256(const QByteArray &ikm, int length)
{
    // RFC 5869 without a salt (the hash's length of zeros) or info
    const QByteArray prk = QMessageAuthenticationCode::hash(ikm, QByteArray(32, '\0'),
                                                            QCryptographicHash::Sha256);
    QByteArray out, block;
    for (char i = 1; out.size() < length; i++) {
        block = QMessageAuthenticationCode::hash(block + i, prk, QCryptographicHash::Sha256);
        out += block;
    }
    out.truncate(length);
    return out;
}

bool SecretExchange::receive(const QString &exchange)
{
    if (!exchange.startsWith(Header))
        return false;
    const QByteArray peerBytes = field(exchange, QStringLiteral("public"));
    if (peerBytes.isEmpty())
        return false;
    const Bn p = prime();
    const Bn peer = fromBytes(peerBytes);
    // (a public key outside 2..p-2 would give a secret anyone can guess)
    Bn limit(BN_dup(p.get()));
    BN_sub_word(limit.get(), 1);
    if (BN_cmp(peer.get(), BN_value_one()) <= 0 || BN_cmp(peer.get(), limit.get()) >= 0)
        return false;
    const Bn x = fromBytes(m_private);
    const Bn shared(BN_new());
    const std::unique_ptr<BN_CTX, CtxDeleter> ctx(BN_CTX_new());
    if (!BN_mod_exp(shared.get(), peer.get(), x.get(), p.get(), ctx.get()))
        return false;
    // (the secret at the prime's full length, leading zeros too: as egg_dh_gen_secret)
    QByteArray ikm = toBytes(shared.get(), BN_num_bytes(p.get()));
    wipe(m_key);
    m_key = hkdfSha256(ikm, KeyLength);
    wipe(ikm);

    wipe(m_received);
    const QByteArray cipherText = field(exchange, QStringLiteral("secret"));
    if (cipherText.isEmpty())
        return true;
    const QByteArray iv = field(exchange, QStringLiteral("iv"));
    if (iv.size() != IvLength || cipherText.size() % 16)
        return false;
    const std::unique_ptr<EVP_CIPHER_CTX, CipherDeleter> cipher(EVP_CIPHER_CTX_new());
    QByteArray plain(cipherText.size() + 16, Qt::Uninitialized);
    int n = 0, last = 0;
    const auto *in = reinterpret_cast<const unsigned char *>(cipherText.constData());
    auto *out = reinterpret_cast<unsigned char *>(plain.data());
    if (!EVP_DecryptInit_ex(cipher.get(), EVP_aes_128_cbc(), nullptr,
                            reinterpret_cast<const unsigned char *>(m_key.constData()),
                            reinterpret_cast<const unsigned char *>(iv.constData()))
        || !EVP_DecryptUpdate(cipher.get(), out, &n, in, int(cipherText.size()))
        || !EVP_DecryptFinal_ex(cipher.get(), out + n, &last)) {
        wipe(plain);
        return false;
    }
    plain.truncate(n + last);
    m_received = plain;
    wipe(plain);
    return true;
}

QString SecretExchange::send(const QByteArray &secret) const
{
    if (m_key.size() != KeyLength)
        return {};
    QByteArray iv(IvLength, Qt::Uninitialized);
    if (RAND_bytes(reinterpret_cast<unsigned char *>(iv.data()), IvLength) != 1)
        return {};
    const std::unique_ptr<EVP_CIPHER_CTX, CipherDeleter> cipher(EVP_CIPHER_CTX_new());
    QByteArray encrypted(secret.size() + 16, Qt::Uninitialized);
    int n = 0, last = 0;
    auto *out = reinterpret_cast<unsigned char *>(encrypted.data());
    if (!EVP_EncryptInit_ex(cipher.get(), EVP_aes_128_cbc(), nullptr,
                            reinterpret_cast<const unsigned char *>(m_key.constData()),
                            reinterpret_cast<const unsigned char *>(iv.constData()))
        || !EVP_EncryptUpdate(cipher.get(), out, &n,
                              reinterpret_cast<const unsigned char *>(secret.constData()), int(secret.size()))
        || !EVP_EncryptFinal_ex(cipher.get(), out + n, &last))
        return {};
    encrypted.truncate(n + last);
    return begin() + QStringLiteral("secret=") + QString::fromLatin1(encrypted.toBase64())
           + QStringLiteral("\niv=") + QString::fromLatin1(iv.toBase64()) + u'\n';
}
