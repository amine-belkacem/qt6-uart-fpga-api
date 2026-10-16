#pragma once
#include <QString>
#include <QObject>
#include <QSerialPort>

class FpgaUart : public QObject
{
    Q_OBJECT
public:


    // 1) Pour brancher les signaux debug console (comme dans main)
    void setupDebugConsoleSignals();

    // 2) Pour demander à l'utilisateur un port (console)
    static QString pickPortInteractif();

    // 3) Pour faire le test "choisir port + connecter"
    bool connectInteractive(int baud = 9600);


    // Option B : [TYPE][LEN][PAYLOAD]
    qint64 sendTypeLenPayload(quint8 type, const QByteArray& payload);

    // Option C : STX/LEN/DATA/CHK/ETX
    // qint64 sendFrameProtocol(const QByteArray& payload);


    explicit FpgaUart(QObject *parent = nullptr);

    bool connectPort(const QString& portName, int baud = 9600);
    void disconnectPort();
    bool isConnected() const;

    qint64 sendAscii(const QString& text);
    qint64 sendBytes(const QByteArray& data);

signals:

    // B : message structuré
    void messageReceived(quint8 type, const QByteArray& payload);

    // C : trame protocole complet
    //void frameReceived(const QByteArray& payload);

    void connected();
    void disconnected();
    void bytesReceived(const QByteArray& data);
    void errorOccured(const QString& msg);

private slots:
    void onReadyRead();
    void onError(QSerialPort::SerialPortError err);

private:

    // la classe de test (tests/tst_fpgauart.cpp) a besoin d'acceder au buffer
    // et au parseur B pour les tester sans FPGA
    friend class TestFpgaUart;

    QByteArray m_rxBuffer;

    // parsing B/C (appelés depuis onReadyRead)
    void parseTypeLenPayload();
    //void parseFramedProtocol();

    static quint8 xorChecksum(const QByteArray& data);

    QSerialPort m_port;
};
