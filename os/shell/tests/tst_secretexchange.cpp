#include "../src/secretexchange.h"

#include <QtTest>

class TestSecretExchange : public QObject
{
    Q_OBJECT
private slots:
    void hkdf()
    {
        // RFC 5869's test case 3: SHA-256, no salt, no info
        const QByteArray okm = SecretExchange::hkdfSha256(QByteArray(22, '\x0b'), 42);
        QCOMPARE(okm.toHex(), QByteArray("8da4e775a563c18f715f802a063c5a31b8a11f5c5ee1879ec3454e5f3c738d2d"
                                         "9d201395faa4b61a96c8"));
    }
    void roundTrip()
    {
        SecretExchange prompter, client;
        QVERIFY(client.receive(prompter.begin()));
        QVERIFY(prompter.receive(client.begin()));
        const QString sent = prompter.send("1234 æøå");
        QVERIFY(sent.contains(QStringLiteral("secret=")));
        QVERIFY(client.receive(sent));
        QCOMPARE(client.received(), QByteArray("1234 æøå"));
    }
    void badInput()
    {
        SecretExchange a;
        QVERIFY(!a.receive(QStringLiteral("nothing")));
        QVERIFY(!a.receive(QStringLiteral("[sx-aes-1]\n")));
        // the public key 1 (a shared secret anyone can work out) is refused
        QVERIFY(!a.receive(QStringLiteral("[sx-aes-1]\npublic=AQ==\n")));
        QVERIFY(a.send("x").isEmpty());     // no peer yet
    }
};

QTEST_APPLESS_MAIN(TestSecretExchange)
#include "tst_secretexchange.moc"
