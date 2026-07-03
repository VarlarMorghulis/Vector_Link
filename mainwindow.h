#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include "firmwareprogressbar.h"
#include "plotwidget.h"

#include <QAction>
#include <QByteArray>
#include <QComboBox>
#include <QIcon>
#include <QLabel>
#include <QListWidget>
#include <QMainWindow>
#include <QMenu>
#include <QPushButton>
#include <QSerialPort>
#include <QStackedLayout>
#include <QTimer>
#include <QToolButton>

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private slots:
    void refreshPorts();
    void toggleSerial();
    void handleSerialError(QSerialPort::SerialPortError error);
    void updateChannelAvailability();
    void importLatestFirmware();
    void uploadSelectedFirmware();
    void cancelFirmwareUpload();

private:
    struct AxisUi
    {
        AxisPlotWidget *plot = nullptr;
        QToolButton *selector = nullptr;
        QMenu *menu = nullptr;
        QWidget *wrap = nullptr;
        QList<QAction *> actions;
        QList<PlotChannel> channels;
    };

    QSerialPort *m_serial = nullptr;
    quint8 m_paramSeq = 0;
    QByteArray m_paramRxBuffer;
    bool m_expectedSerialClose = false;
    bool m_serialDisconnectWarningShown = false;
    QTimer *m_portScanTimer = nullptr;
    QComboBox *m_portCombo = nullptr;
    QPushButton *m_connectButton = nullptr;
    QLabel *m_totalChannelsLabel = nullptr;
    QIcon m_connectIconOff;
    QIcon m_connectIconOn;
    QList<QPushButton *> m_modeButtons;
    QList<AxisUi> m_axes;
    QWidget *m_leftPanel = nullptr;
    QWidget *m_plotPanel = nullptr;
    QWidget *m_emptyPanel = nullptr;
    QWidget *m_firmwarePanel = nullptr;
    QWidget *m_parameterPanel = nullptr;
    QListWidget *m_firmwareList = nullptr;
    FirmwareProgressBar *m_firmwareLoadProgress = nullptr;
    FirmwareProgressBar *m_firmwareUploadProgress = nullptr;
    QPushButton *m_firmwareDownloadLatestButton = nullptr;
    QPushButton *m_firmwareUploadButton = nullptr;
    QPushButton *m_firmwareCancelButton = nullptr;
    class FirmwareUpdater *m_firmwareUpdater = nullptr;

    QWidget *createRail();
    QWidget *createLeftPanel();
    QWidget *createPlotPanel();
    QWidget *createFirmwarePanel();
    QWidget *createParameterPanel();
    QWidget *createControlCard();
    QWidget *createParameterTable();
    QWidget *createSerialPanel();
    QPushButton *makeModeButton(const QString &iconPath, bool active = false);
    QPushButton *makeButton(const QString &text, bool primary = false);
    AxisUi createAxis(const QString &title,
                      const QString &unit,
                      const QList<PlotChannel> &channels,
                      const QStringList &defaults);

    int enabledChannelCount() const;
    void styleApp();
    void updateSerialState(bool connected);
    bool sendParameterWrite(quint16 paramId, float value);
    bool readParameterValue(quint16 paramId, float *value);
    void closeSerialPort(bool expectedClose);
    void handleUnexpectedSerialDisconnect();
    void setMode(int index);
};
#endif // MAINWINDOW_H
