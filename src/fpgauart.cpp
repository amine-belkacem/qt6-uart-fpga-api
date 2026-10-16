#include "fpgauart.h"
#include <QSerialPortInfo>
#include <QTextStream>
#include <QDebug>


/*
Classe : FpgaUart
Role :
    Gerer la communication UART entre le PC et le FPGA.
    Cette classe s'occupe de l'ouverture du port, de l'envoi,
    de la reception et du debug de la liaison serie.
*/


// debut des signaux
void FpgaUart::setupDebugConsoleSignals()
/*
E : aucune
S : aucune
R : Connecte tous les signaux de la classe UART vers la console pour afficher
    les informations de debug (connexion, reception et erreurs).
    C'est utile avant d'avoir une GUI.
*/
{
    QObject::connect(this, &FpgaUart::connected, [](){
        qDebug() << "UART connected.";
    });

    QObject::connect(this, &FpgaUart::disconnected, [](){
        qDebug() << "UART disconnected.";
    });

    QObject::connect(this, &FpgaUart::bytesReceived, [](const QByteArray& data){
        qDebug() << "RX RAW:" << data;
        qDebug() << "RX HEX:" << data.toHex(' ');
    });

    QObject::connect(this, &FpgaUart::messageReceived, [](quint8 type, const QByteArray& payload){
        qDebug() << "RX B type=" << type << " payload=" << payload << " hex=" << payload.toHex(' ');
    });

    /*QObject::connect(this, &FpgaUart::frameReceived, [](const QByteArray& payload){
        qDebug() << "RX C payload=" << payload << " hex=" << payload.toHex(' ');
    }); à suprimmer */

    QObject::connect(this, &FpgaUart::errorOccured, [](const QString& msg){
        qDebug() << "ERROR:" << msg;
    });
}
// fin des signaux

// debut de la recherche de ports utilise
QString FpgaUart::pickPortInteractif()
/*
E : aucune
S : QString -> nom du port serie choisi par l'utilisateur
R : Affiche la liste des ports series disponibles sur la machine
    et permet a lutilisateur d'en choisir un depuis la console.
*/
{
    QTextStream in(stdin);
    QTextStream out(stdout);

    const auto ports = QSerialPortInfo::availablePorts();
    out << "Ports disponibles:\n";
    for (int i = 0; i < ports.size(); ++i) {
        out << "  [" << i << "] "
            << ports[i].portName()
            << " - " << ports[i].description()
            << " (" << ports[i].manufacturer() << ")\n";
    }

    out << "Choisis l'index du port: ";
    out.flush();

    int idx = -1;
    in >> idx;

    if (idx < 0 || idx >= ports.size())
        return {};

    return ports[idx].portName();
}
// din de la recherche de ports utilise

bool FpgaUart::connectInteractive(int baud)
/*
E : baud -> vitesse de communication (par defaut 9600)
S : bool -> true si la connexion est reussie
R : Permet de choisir un port serie puis d'ouvrir la connexion UART
    avec les parametres standards.
*/
{
    const QString port = FpgaUart::pickPortInteractif();
    if (port.isEmpty()) {
        emit errorOccured("Aucun port choisi, fin.");
        return false;
    }

    if (!connectPort(port, baud)) {
        return false;
    }

    return true;
}


quint8 FpgaUart::xorChecksum(const QByteArray& data)
{
    quint8 c = 0;
    for (unsigned char b : data) c ^= b;
    return c;
}
//option B
qint64 FpgaUart::sendTypeLenPayload(quint8 type, const QByteArray& payload)
{
    if (!m_port.isOpen()) {
        emit errorOccured("Send B failed: port not open");
        return -1;
    }
    if (payload.size() > 255) {
        emit errorOccured("Send B failed: payload too long (max 255)");
        return -1;
    }

    QByteArray msg;
    msg.append(char(type));
    msg.append(char(payload.size()));
    msg.append(payload);

    return m_port.write(msg);
}
//option C
/*qint64 FpgaUart::sendFrameProtocol(const QByteArray& payload)
{
    if (!m_port.isOpen()) {
        emit errorOccured("Send C failed: port not open");
        return -1;
    }
    if (payload.size() > 255) {
        emit errorOccured("Send C failed: payload too long (max 255)");
        return -1;
    }

    QByteArray frame;
    frame.append(char(0x02));                 // STX
    frame.append(char(payload.size()));       // LEN
    frame.append(payload);                    // DATA
    frame.append(char(xorChecksum(payload))); // CHK
    frame.append(char(0x03));                 // ETX

    return m_port.write(frame);
}  à suprimmer*/


FpgaUart::FpgaUart(QObject *parent)
    : QObject(parent)
{
    connect(&m_port, &QSerialPort::readyRead, this, &FpgaUart::onReadyRead);
    connect(&m_port, &QSerialPort::errorOccurred, this, &FpgaUart::onError);
}

bool FpgaUart::connectPort(const QString& portName, int baud)
/*
E :
    portName -> nom du port serie
    baud -> vitesse de communication

S :
    bool -> indique si la connexion a reussi

R :
    Configure et ouvre le port serie avec les parametres UART
    classiques (9600, 8 bits, pas de parite, 1 stop bit).
*/

{


    if (m_port.isOpen())
        m_port.close();

    m_port.setPortName(portName);
    m_port.setBaudRate(baud);
    m_port.setDataBits(QSerialPort::Data8);
    m_port.setParity(QSerialPort::NoParity);
    m_port.setStopBits(QSerialPort::OneStop);
    m_port.setFlowControl(QSerialPort::NoFlowControl);

    if (!m_port.open(QIODevice::ReadWrite)) {
        emit errorOccured("Open failed: " + m_port.errorString());
        return false;
    }

    emit connected();
    return true;
}

void FpgaUart::disconnectPort()
/*
E : aucune
S : aucune
R : Ferme la connexion serie si elle est ouverte.
*/


{
    if (m_port.isOpen()) {
        m_port.close();
        emit disconnected();
    }
}

bool FpgaUart::isConnected() const

/*
E : aucune
S : bool -> indique si le port serie est ouvert
R : Permet de savoir si la communication UART est active.
*/
{
    return m_port.isOpen();
}

qint64 FpgaUart::sendAscii(const QString& text)

/*
E :
    text -> texte a envoyer

S :
    nombre d'octets envoyes

R :
    Convertit le texte en ASCII puis l'envoie sur le port serie.
*/
{
    // ASCII simple : 1 char = 1 octet (bien pour FPGA)
    return sendBytes(text.toLatin1());
}

qint64 FpgaUart::sendBytes(const QByteArray& data)

/*
E :
    data -> tableau d'octets a envoyer

S :
    nombre d'octets envoyes

R :
    Envoie directement les octets sur la liaison UART.
*/
{
    if (!m_port.isOpen()) {
        emit errorOccured("Send failed: port not open");
        return -1;
    }
    return m_port.write(data);
}

void FpgaUart::onReadyRead()

/*
E : aucune
S : aucune
R :
    Fonction appelee automatiquement par Qt lorsque des
    donnees arrivent sur le port serie. Les octets sont lus
    puis transmis au reste du programme via le signal bytesReceived.
*/
{
    const QByteArray data = m_port.readAll();
    if (data.isEmpty())
        return;

    // Option A : toujours dispo (debug)
    emit bytesReceived(data);

    // Buffer pour parser B/C
    m_rxBuffer.append(data);

    // On peux commenter/décommenter selon ce que on testes
    // parseTypeLenPayload();    // Option B
    // parseFramedProtocol();    // Option C à suprimmer

    // Par défaut: on ne parse rien tant que FPGA n'est pas prêt
    // (Option A seulement)
    m_rxBuffer.clear();
}


void FpgaUart::onError(QSerialPort::SerialPortError err)

/*
E :
    err -> type d'erreur renvoyee par Qt

S :
    aucune

R :
    Gere les erreurs du port serie et les transmet
    au programme via le signal errorOccured.
*/
{
    if (err == QSerialPort::NoError)
        return;

    emit errorOccured("UART error: " + m_port.errorString());
}

// parseur B
void FpgaUart::parseTypeLenPayload()


/*
E : aucune
S : aucune (mais emet un signal messageReceived)

R :
    Decode les messages au format :
    TYPE / LONGUEUR / MESSAGE
    puis transmet le resultat au reste du programme.
*/
{
    while (true) {
        if (m_rxBuffer.size() < 2) return;

        const quint8 type = (quint8)m_rxBuffer[0];
        const quint8 len  = (quint8)m_rxBuffer[1];

        if (m_rxBuffer.size() < 2 + len) return;

        const QByteArray payload = m_rxBuffer.mid(2, len);
        emit messageReceived(type, payload);

        m_rxBuffer.remove(0, 2 + len);
    }
}
// parseur C
/*void FpgaUart::parseFramedProtocol()
{
    while (true) {
        int stx = m_rxBuffer.indexOf(char(0x02));
        if (stx < 0) { m_rxBuffer.clear(); return; }
        if (stx > 0) m_rxBuffer.remove(0, stx);

        if (m_rxBuffer.size() < 2) return;

        const int len = (quint8)m_rxBuffer[1];
        const int full = 1 + 1 + len + 1 + 1; // STX LEN DATA CHK ETX
        if (m_rxBuffer.size() < full) return;

        if ((quint8)m_rxBuffer[full - 1] != 0x03) {
            m_rxBuffer.remove(0, 1);
            continue;
        }

        const QByteArray payload = m_rxBuffer.mid(2, len);
        const quint8 chk = (quint8)m_rxBuffer[2 + len];

        if (chk != xorChecksum(payload)) {
            emit errorOccured("Frame C: checksum invalid");
            m_rxBuffer.remove(0, full);
            continue;
        }

        emit frameReceived(payload);
        m_rxBuffer.remove(0, full);
    }
}  à suprimmer */
