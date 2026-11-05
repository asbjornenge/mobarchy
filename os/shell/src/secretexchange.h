// The Secret Exchange protocol, sx-aes-1: how a secret typed in a prompt reaches
// gnome-keyring-daemon over D-Bus without being readable on the bus. As GCR's
// (gcr-secret-exchange.c): Diffie-Hellman in RFC 3526's 1536-bit group, the transport key from
// HKDF-SHA256 (no salt, no info, 16 bytes), the secret in AES-128-CBC with PKCS#7 padding, all
// in a little key file:
//   [sx-aes-1]
//   public=<base64>
//   secret=<base64>     (with a secret)
//   iv=<base64>
#pragma once

#include <QByteArray>
#include <QString>

class SecretExchange
{
public:
    SecretExchange();
    ~SecretExchange();
    SecretExchange(const SecretExchange &) = delete;
    SecretExchange &operator=(const SecretExchange &) = delete;

    // Our public key, nothing else: the first message, and an answer without a secret.
    QString begin() const;
    // The other side's message: its public key (the transport key follows from it) and a
    // secret, if there is one (received()).
    bool receive(const QString &exchange);
    // A secret for the other side; receive() must have succeeded. Empty on failure.
    QString send(const QByteArray &secret) const;
    QByteArray received() const { return m_received; }

    static QByteArray hkdfSha256(const QByteArray &ikm, int length);

private:
    QByteArray m_private;
    QByteArray m_public;
    QByteArray m_key;       // the transport key
    QByteArray m_received;
};
