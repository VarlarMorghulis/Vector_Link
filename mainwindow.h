#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include "firmwareprogressbar.h"
#include "plotwidget.h"

#include <QAbstractButton>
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
#include <QVector>

#include <functional>

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;
    void preloadDeferredPages();
    void preloadDeferredPagesAsync(std::function<void()> finished);
    static void beginStartupPopupSuppression();
    static void endStartupPopupSuppression();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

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

    struct ParameterBinding
    {
        quint16 paramId = 0;
        bool writable = true;
        bool readable = true;
        std::function<bool(double *)> readUiValue;
        std::function<void(double)> writeUiValue;
        std::function<void()> restoreDefault;
    };

    struct ParameterUiBinding
    {
        QString key;
        QObject *owner = nullptr;
        std::function<void(double)> writeUiValue;
    };

    enum class DebugDisplayMode
    {
        MotorReleased,
        CurrentMode,
        SpeedMode,
        PositionMode,
        MotorIdentification,
        EncoderCalibration,
    };

    enum class DebugFault
    {
        None,
        CurrentOffsetError,
        EncoderError,
        PolePairsError,
        CanTimeout,
        ResistanceTooHigh,
        InductanceTooHigh,
        FluxTooHigh,
        OverCurrent,
        OverVoltage,
        UnderVoltage,
        OverTemperature,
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
    QWidget *m_workArea = nullptr;
    QWidget *m_topReserve = nullptr;
    QWidget *m_paramActionPanel = nullptr;
    QWidget *m_topStatusPanel = nullptr;
    QLabel *m_topModeValue = nullptr;
    QLabel *m_topFaultValue = nullptr;
    QPushButton *m_topClearFaultButton = nullptr;
    DebugDisplayMode m_topDisplayMode = DebugDisplayMode::MotorReleased;
    DebugFault m_topFault = DebugFault::None;
    QListWidget *m_firmwareList = nullptr;
    FirmwareProgressBar *m_firmwareLoadProgress = nullptr;
    FirmwareProgressBar *m_firmwareUploadProgress = nullptr;
    QPushButton *m_firmwareDownloadLatestButton = nullptr;
    QPushButton *m_firmwareUploadButton = nullptr;
    QPushButton *m_firmwareCancelButton = nullptr;
    QAbstractButton *m_paramDefaultButton = nullptr;
    QAbstractButton *m_paramDownloadAllButton = nullptr;
    QAbstractButton *m_paramUploadAllButton = nullptr;
    QVector<ParameterBinding> m_parameterBindings;
    QVector<ParameterUiBinding> m_parameterUiBindings;
    bool m_syncingParameterUi = false;
    bool m_parameterPanelInitialized = false;
    bool m_debugPanelsInitialized = false;
    class FirmwareUpdater *m_firmwareUpdater = nullptr;

    QWidget *createRail();
    QWidget *createLeftPanel();
    QWidget *createPlotPanel();
    QWidget *createFirmwarePanel();
    QWidget *createParameterPanel();
    QWidget *createControlCard();
    QWidget *createParameterTable();
    QWidget *createSerialPanel();
    QWidget *createParameterActionPanel();
    QWidget *createTopStatusPanel();
    QPushButton *makeModeButton(const QString &iconPath, bool active = false);
    QPushButton *makeButton(const QString &text, bool primary = false);
    AxisUi createAxis(const QString &title,
                      const QString &unit,
                      const QList<PlotChannel> &channels,
                      const QStringList &defaults,
                      QWidget *parent);

    int enabledChannelCount() const;
    void styleApp();
    void updateSerialState(bool connected);
    bool sendParameterWrite(quint16 paramId, float value);
    bool sendParameterWriteConfirmed(quint16 paramId, float value, float *confirmedValue = nullptr);
    bool readParameterValue(quint16 paramId, float *value);
    bool saveParametersToFlash();
    bool waitForParameterResponse(quint8 seq,
                                  quint8 expectedOp,
                                  int expectedPayloadLen,
                                  bool expectParamId,
                                  quint16 paramId,
                                  float *value,
                                  quint8 *status,
                                  int timeoutMs);
    void restoreDefaultParameters();
    void downloadAllParameters();
    void uploadAllParameters();
    void setParameterActionButtonsEnabled(bool enabled);
    void registerParameterUiBinding(const QString &key, QObject *owner, std::function<void(double)> writeUiValue);
    void syncParameterUiValue(const QString &key, QObject *source, double value);
    void ensureParameterPanelCreated();
    void ensureDebugPanelsCreated();
    void positionParameterActionPanel();
    void setTopDisplayMode(DebugDisplayMode mode);
    void setTopFault(DebugFault fault);
    void refreshTopStatusUi();
    static QString topDisplayModeText(DebugDisplayMode mode);
    static QString topFaultText(DebugFault fault);
    void closeSerialPort(bool expectedClose);
    void handleUnexpectedSerialDisconnect();
    void setMode(int index);
};
#endif // MAINWINDOW_H
