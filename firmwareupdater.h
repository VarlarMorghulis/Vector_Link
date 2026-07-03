#ifndef FIRMWAREUPDATER_H
#define FIRMWAREUPDATER_H

#include <QByteArray>
#include <QElapsedTimer>
#include <QObject>
#include <QSerialPort>
#include <QString>

class FirmwareUpdater : public QObject
{
    Q_OBJECT

public:
    explicit FirmwareUpdater(QSerialPort *serial, QObject *parent = nullptr);

    bool uploadHexFile(const QString &path, QString *errorMessage = nullptr);
    void cancel();

signals:
    void progressChanged(int percent, const QString &status);

private:
    enum class AckResult
    {
        Ok,
        Timeout,
        ErrorStatus,
        Disconnected
    };

    struct FirmwareImage
    {
        QByteArray data;
        quint32 baseAddress = 0;
        quint32 crc32 = 0;
    };

    bool parseHexFile(const QString &path, FirmwareImage *image, QString *errorMessage) const;
    bool sendCommand(quint8 op,
                     const QByteArray &payload,
                     QString *errorMessage,
                     int timeoutMs = 1500,
                     int retries = 3,
                     bool ackReq = false);
    QByteArray buildFrame(quint8 op, const QByteArray &payload, bool ackReq);
    AckResult waitForAck(quint8 seq, quint8 op, QString *errorMessage, int timeoutMs, quint8 *statusCode = nullptr);
    bool requestBootloaderEntry();
    bool reconnectDevice(const QString &preferredPort, QString *errorMessage);
    bool deviceStillPresent() const;

    static quint16 crc16Ccitt(const QByteArray &data);
    static quint32 crc32(const QByteArray &data);
    static void appendU32(QByteArray *data, quint32 value);

    QSerialPort *m_serial = nullptr;
    QByteArray m_rxBuffer;
    quint8 m_seq = 0;
    bool m_cancelled = false;
    mutable QElapsedTimer m_presenceCheckTimer;
    mutable bool m_lastPresence = true;
};

#endif
