#include <QCoreApplication>
#include <QSerialPortInfo>
#include <QTextStream>
#include <QTimer>
#include <QDebug>
#include "fpgauart.h"


int main(int argc, char *argv[])
{
    QCoreApplication a(argc, argv);

    FpgaUart uart;

    uart.setupDebugConsoleSignals();

    if (!uart.connectInteractive(9600)) {
        return 0;
    }


    // juste un test
    QTimer::singleShot(1000, [&uart](){
        qint64 n1 = uart.sendAscii("a");
        qint64 n2 = uart.sendAscii("HELLO\n");
        qDebug() << "TX bytes a=" << n1 << " HELLO=" << n2;
    });

    return a.exec();
}
// fin juste un test

