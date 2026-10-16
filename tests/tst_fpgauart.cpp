#include <QtTest>
#include <QSerialPort>
#include <QSignalSpy>
#include "fpgauart.h"

/*
Tests de l'API FpgaUart avec QTest.

Je reprends les memes stimuli que pendant mes tests sur la Basys3 :
"a", "HELLO\n", les octets 01 02 03, le message B "01 05 HELLO" et la reponse "OK".

Chaque verification affiche "OK ..." si c'est bon, ou
"ECHEC ... : obtenu X, attendu Y" sinon, et le test s'arrete en erreur.
Si un seul test echoue, le programme renvoie un code != 0 (donc la CI passe au rouge).

Le test loopback a besoin de deux ports serie relies entre eux.
Sur la CI (Linux) je les cree avec socat, ce qui remplace la carte FPGA :
    FPGAUART_PORT_A = port utilise par l'API
    FPGAUART_PORT_B = port qui joue le role du FPGA
Si ces variables ne sont pas definies (ex : sur Windows), ce test est saute.
*/

// affichage lisible des valeurs dans les messages
static QString toStr(const QByteArray& b) { return "[" + QString::fromLatin1(b.toHex(' ')) + "]"; }
static QString toStr(const QString& s)    { return "\"" + s + "\""; }
static QString toStr(bool v)              { return v ? "true" : "false"; }
static QString toStr(quint8 v)            { return QString("0x%1").arg(v, 2, 16, QChar('0')); }
template <typename T>
static QString toStr(const T& v)          { return QString::number(v); }

// compare une valeur obtenue a la valeur attendue
#define CHECK_EQ(label, obtenu, attendu)                                          \
    do {                                                                          \
        const auto o_ = (obtenu);                                                 \
        const auto a_ = (attendu);                                                \
        if (o_ == a_) {                                                           \
            qInfo().noquote() << "OK" << label << ":" << toStr(o_);               \
        } else {                                                                  \
            QFAIL(qPrintable(QString("ECHEC %1 : obtenu %2, attendu %3")          \
                                 .arg(label, toStr(o_), toStr(a_))));             \
        }                                                                         \
    } while (0)

// lit sur un QSerialPort jusqu'a avoir n octets (ou timeout)
// QSerialPort::write() est asynchrone : les octets ne partent que quand la boucle
// d'evenements Qt tourne (dans main.cpp c'est a.exec()). Ici il n'y en a pas,
// donc je la fais tourner a la main avec processEvents() pendant l'attente.
static QByteArray readExactly(QSerialPort& port, int n, int timeoutMs = 2000)
{
    QByteArray all;
    QElapsedTimer timer;
    timer.start();
    while (all.size() < n && timer.elapsed() < timeoutMs) {
        QCoreApplication::processEvents();
        if (port.waitForReadyRead(20))
            all += port.readAll();
    }
    return all;
}

class TestFpgaUart : public QObject
{
    Q_OBJECT

private slots:
    void sendWithoutPort();
    void connectPortInvalid();
    void xorChecksum();
    void parseTypeLenPayload();
    void loopbackWithVirtualPorts();
};

void TestFpgaUart::sendWithoutPort()
/*
R : sans port ouvert, les fonctions d'envoi doivent refuser (-1)
    et emettre errorOccured avec le bon message.
*/
{
    FpgaUart uart;
    QSignalSpy errors(&uart, &FpgaUart::errorOccured);

    CHECK_EQ("isConnected() au demarrage", uart.isConnected(), false);

    CHECK_EQ("sendAscii(\"a\") sans port", uart.sendAscii("a"), qint64(-1));
    CHECK_EQ("message d'erreur sendAscii", errors.takeFirst().at(0).toString(),
             QString("Send failed: port not open"));

    const QByteArray data("\x01\x02\x03", 3);
    CHECK_EQ("sendBytes(01 02 03) sans port", uart.sendBytes(data), qint64(-1));
    CHECK_EQ("message d'erreur sendBytes", errors.takeFirst().at(0).toString(),
             QString("Send failed: port not open"));

    CHECK_EQ("sendTypeLenPayload(1, HELLO) sans port",
             uart.sendTypeLenPayload(1, "HELLO"), qint64(-1));
    CHECK_EQ("message d'erreur sendTypeLenPayload", errors.takeFirst().at(0).toString(),
             QString("Send B failed: port not open"));
}

void TestFpgaUart::connectPortInvalid()
/*
R : un port qui n'existe pas -> connectPort renvoie false,
    pas de signal connected, et une erreur "Open failed: ..."
*/
{
    FpgaUart uart;
    QSignalSpy errors(&uart, &FpgaUart::errorOccured);
    QSignalSpy connectedSpy(&uart, &FpgaUart::connected);

    CHECK_EQ("connectPort(port inexistant)", uart.connectPort("PORT_INEXISTANT", 9600), false);
    CHECK_EQ("signal connected emis", int(connectedSpy.count()), 0);
    CHECK_EQ("isConnected() apres echec", uart.isConnected(), false);

    // QSerialPort peut aussi emettre son propre errorOccurred (-> "UART error: ..."),
    // donc je cherche le message "Open failed" parmi toutes les erreurs recues
    bool openFailedSeen = false;
    for (const auto& args : errors)
        if (args.at(0).toString().startsWith("Open failed:"))
            openFailedSeen = true;
    CHECK_EQ("erreur \"Open failed\" emise", openFailedSeen, true);
}

void TestFpgaUart::xorChecksum()
/*
R : verifie le checksum XOR (garde pour le protocole C).
    01 ^ 02 ^ 03 = 00
    H ^ E ^ L ^ L ^ O = 48 ^ 45 ^ 4C ^ 4C ^ 4F = 42
*/
{
    CHECK_EQ("xor(01 02 03)", FpgaUart::xorChecksum(QByteArray("\x01\x02\x03", 3)), quint8(0x00));
    CHECK_EQ("xor(HELLO)", FpgaUart::xorChecksum("HELLO"), quint8(0x42));
    CHECK_EQ("xor(vide)", FpgaUart::xorChecksum(QByteArray()), quint8(0x00));
}

void TestFpgaUart::parseTypeLenPayload()
/*
R : teste le parseur B [TYPE][LEN][PAYLOAD] en remplissant directement le buffer
    (comme si les octets venaient du FPGA).
*/
{
    FpgaUart uart;
    QSignalSpy msgs(&uart, &FpgaUart::messageReceived);

    // cas 1 : l'exemple du rapport, 01 05 HELLO
    uart.m_rxBuffer = QByteArray("\x01\x05", 2) + "HELLO";
    uart.parseTypeLenPayload();
    CHECK_EQ("cas 1 : nb messages", int(msgs.count()), 1);
    QList<QVariant> m = msgs.takeFirst();
    CHECK_EQ("cas 1 : type", m.at(0).value<quint8>(), quint8(1));
    CHECK_EQ("cas 1 : payload", m.at(1).toByteArray(), QByteArray("HELLO"));
    CHECK_EQ("cas 1 : buffer vide apres", int(uart.m_rxBuffer.size()), 0);

    // cas 2 : deux messages colles dans la meme reception : 02 02 OK + 03 01 A
    uart.m_rxBuffer = QByteArray("\x02\x02", 2) + "OK" + QByteArray("\x03\x01", 2) + "A";
    uart.parseTypeLenPayload();
    CHECK_EQ("cas 2 : nb messages", int(msgs.count()), 2);
    m = msgs.takeFirst();
    CHECK_EQ("cas 2 : type msg 1", m.at(0).value<quint8>(), quint8(2));
    CHECK_EQ("cas 2 : payload msg 1", m.at(1).toByteArray(), QByteArray("OK"));
    m = msgs.takeFirst();
    CHECK_EQ("cas 2 : type msg 2", m.at(0).value<quint8>(), quint8(3));
    CHECK_EQ("cas 2 : payload msg 2", m.at(1).toByteArray(), QByteArray("A"));

    // cas 3 : message coupe en deux (01 05 HEL puis LO) -> il doit attendre la suite
    uart.m_rxBuffer = QByteArray("\x01\x05", 2) + "HEL";
    uart.parseTypeLenPayload();
    CHECK_EQ("cas 3 : rien tant que incomplet", int(msgs.count()), 0);
    CHECK_EQ("cas 3 : octets gardes en attente", int(uart.m_rxBuffer.size()), 5);
    uart.m_rxBuffer.append("LO");
    uart.parseTypeLenPayload();
    CHECK_EQ("cas 3 : message complet recu", int(msgs.count()), 1);
    CHECK_EQ("cas 3 : payload", msgs.takeFirst().at(1).toByteArray(), QByteArray("HELLO"));

    // cas 4 : payload vide, 07 00
    uart.m_rxBuffer = QByteArray("\x07\x00", 2);
    uart.parseTypeLenPayload();
    CHECK_EQ("cas 4 : nb messages", int(msgs.count()), 1);
    m = msgs.takeFirst();
    CHECK_EQ("cas 4 : type", m.at(0).value<quint8>(), quint8(7));
    CHECK_EQ("cas 4 : payload vide", m.at(1).toByteArray(), QByteArray());
}

void TestFpgaUart::loopbackWithVirtualPorts()
/*
R : refait mon test materiel, mais avec deux ports virtuels relies (socat)
    a la place de la Basys3 : envoi PC -> "FPGA" puis reponse "FPGA" -> PC.
*/
{
    const QString portA = qEnvironmentVariable("FPGAUART_PORT_A");
    const QString portB = qEnvironmentVariable("FPGAUART_PORT_B");
    if (portA.isEmpty() || portB.isEmpty())
        QSKIP("FPGAUART_PORT_A / FPGAUART_PORT_B non definis (pas de ports virtuels)");

    // le port B joue le role du FPGA
    QSerialPort fpga;
    fpga.setPortName(portB);
    fpga.setBaudRate(9600);
    QVERIFY2(fpga.open(QIODevice::ReadWrite), qPrintable("ECHEC ouverture port B : " + fpga.errorString()));

    FpgaUart uart;
    QSignalSpy connectedSpy(&uart, &FpgaUart::connected);
    QSignalSpy disconnectedSpy(&uart, &FpgaUart::disconnected);
    QSignalSpy rxSpy(&uart, &FpgaUart::bytesReceived);

    CHECK_EQ("connectPort(port A, 9600)", uart.connectPort(portA, 9600), true);
    CHECK_EQ("signal connected", int(connectedSpy.count()), 1);
    CHECK_EQ("isConnected()", uart.isConnected(), true);

    // PC -> FPGA : memes envois que dans main.cpp
    CHECK_EQ("sendAscii(\"a\") nb octets", uart.sendAscii("a"), qint64(1));
    CHECK_EQ("sendAscii(\"HELLO\\n\") nb octets", uart.sendAscii("HELLO\n"), qint64(6));
    CHECK_EQ("octets recus cote FPGA", readExactly(fpga, 7), QByteArray("aHELLO\n"));

    CHECK_EQ("sendBytes(01 02 03) nb octets", uart.sendBytes(QByteArray("\x01\x02\x03", 3)), qint64(3));
    CHECK_EQ("octets binaires cote FPGA", readExactly(fpga, 3), QByteArray("\x01\x02\x03", 3));

    CHECK_EQ("sendTypeLenPayload(1, HELLO) nb octets", uart.sendTypeLenPayload(1, "HELLO"), qint64(7));
    CHECK_EQ("trame B cote FPGA", readExactly(fpga, 7), QByteArray("\x01\x05", 2) + "HELLO");

    // FPGA -> PC : le "FPGA" repond OK, l'API doit le recevoir via onReadyRead
    fpga.write("OK");
    fpga.waitForBytesWritten(1000);

    QByteArray rx;
    QElapsedTimer timer;
    timer.start();
    while (rx.size() < 2 && timer.elapsed() < 2000) {
        rxSpy.wait(100);
        while (!rxSpy.isEmpty())
            rx += rxSpy.takeFirst().at(0).toByteArray();
    }
    CHECK_EQ("reception bytesReceived", rx, QByteArray("OK"));

    uart.disconnectPort();
    CHECK_EQ("signal disconnected", int(disconnectedSpy.count()), 1);
    CHECK_EQ("isConnected() apres disconnectPort", uart.isConnected(), false);
}

QTEST_GUILESS_MAIN(TestFpgaUart)
#include "tst_fpgauart.moc"
