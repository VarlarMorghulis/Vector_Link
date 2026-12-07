#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include "bodeplot.h"
#include "firmwareprogressbar.h"
#include "plotwidget.h"

#include <QAbstractButton>
#include <QAction>
#include <QByteArray>
#include <QColor>
#include <QComboBox>
#include <QElapsedTimer>
#include <QIcon>
#include <QHash>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMainWindow>
#include <QMenu>
#include <QPushButton>
#include <QSerialPort>
#include <QStackedLayout>
#include <QStackedWidget>
#include <QSpinBox>
#include <QTimer>
#include <QToolButton>
#include <QVector>
#include <QVariantMap>

#include <functional>

class QHBoxLayout;
class QCloseEvent;
class QProgressBar;
class AppUpdater;

class MainWindow : public QMainWindow
{
    Q_OBJECT
    friend class SettingsIntegrationTest;
    friend class SetpointSafetyTest;
    friend class HiDpiIconTest;

public:
    MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;
    void preloadDeferredPages();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void closeEvent(QCloseEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private slots:
    void refreshPorts();
    void toggleSerial();
    void handleSerialError(QSerialPort::SerialPortError error);
    void handleSerialReadyRead();
    void readDeviceStatus();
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
        QWidget *legendContainer = nullptr;
        QHBoxLayout *legendLayout = nullptr;
        QList<QAction *> actions;
        QList<PlotChannel> channels;
    };

    struct PendingWaveSample
    {
        double timeSeconds = 0.0;
        double temperatureC = 0.0;
        quint8 validMask = 0;
        QVector<float> values;
    };

    struct WaveChannelRoute
    {
        int axisIndex = -1;
        QString name;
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
        std::function<bool(double *)> readUiValue;
    };

    struct ParamResponse
    {
        quint8 seq = 0;
        quint8 op = 0;
        quint8 status = 0;
        QByteArray payload;
    };

    // One editable field of the analysis page, mapped to a firmware parameter.
    struct AnalysisParamBinding
    {
        quint16 paramId = 0;
        QLineEdit *input = nullptr;
        bool integer = false;
        int decimals = 1;
        int page = 0;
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

    enum class ActiveEncoderTarget
    {
        None,
        OnBoard,
        External,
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
        OverSpeed,
        OverTemperature,
    };

    QSerialPort *m_serial = nullptr;
    quint8 m_paramSeq = 0;
    QByteArray m_paramRxBuffer;
    bool m_expectedSerialClose = false;
    bool m_serialConnectionEstablished = false;
    bool m_serialCloseInProgress = false;
    bool m_serialDisconnectWarningShown = false;
    QTimer *m_portScanTimer = nullptr;
    QTimer *m_statusPollTimer = nullptr;
    QTimer *m_topStatusBreathTimer = nullptr;
    QTimer *m_waveRenderTimer = nullptr;
    QComboBox *m_portCombo = nullptr;
    QPushButton *m_connectButton = nullptr;
    QLabel *m_totalChannelsLabel = nullptr;
    QIcon m_connectIconOff;
    QIcon m_connectIconOn;
    QList<QPushButton *> m_modeButtons;
    QList<AxisUi> m_axes;
    QAbstractButton *m_waveRunButton = nullptr;
    QAbstractButton *m_waveClearButton = nullptr;
    QAbstractButton *m_waveSaveButton = nullptr;
    QAbstractButton *m_waveAutoScaleButton = nullptr;
    QAbstractButton *m_waveVerticalZoomButton = nullptr;
    QAbstractButton *m_waveHorizontalZoomButton = nullptr;
    QSpinBox *m_waveChannelLimitSpin = nullptr;
    WaveTemperatureBar *m_waveTemperatureBar = nullptr;
    QWidget *m_leftPanel = nullptr;
    QWidget *m_plotPanel = nullptr;
    QWidget *m_settingsPanel = nullptr;
    bool m_rememberParameters = false;
    QString m_csvExportDirectory;
    QVariantMap m_savedParameterValues;
    QWidget *m_firmwarePanel = nullptr;
    QWidget *m_parameterPanel = nullptr;
    QWidget *m_analysisPanel = nullptr;
    QWidget *m_workArea = nullptr;
    QWidget *m_topReserve = nullptr;
    QWidget *m_paramActionPanel = nullptr;
    QWidget *m_topStatusPanel = nullptr;
    QLabel *m_topModeIcon = nullptr;
    QLabel *m_topFaultIcon = nullptr;
    QLabel *m_topModeValue = nullptr;
    QLabel *m_topFaultValue = nullptr;
    QPushButton *m_topClearFaultButton = nullptr;
    QPushButton *m_debugRunButton = nullptr;
    QPushButton *m_debugStopButton = nullptr;
    DebugDisplayMode m_topDisplayMode = DebugDisplayMode::MotorReleased;
    DebugFault m_topFault = DebugFault::None;
    int m_deviceModeRaw = 0;
    int m_deviceErrorRaw = 0;
    bool m_debugRunLocked = false;
    // Last calibration mode (4 = Calib_Motor_R_L_Flux, 5 = Calib_EncoderOffset)
    // observed from the device. The firmware leaves a calibration through the
    // transient Save_Param mode before Motor_Disable, so the host cannot rely on
    // the immediately preceding mode alone to decide that calibration finished.
    int m_lastCalibrationMode = 0;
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
    QVector<ParamResponse> m_paramResponses;
    QVector<PendingWaveSample> m_pendingWaveSamples;
    QVector<quint16> m_waveActiveChannelIds;
    QVector<WaveChannelRoute> m_waveActiveChannelRoutes;
    QStringList m_waveSelectionOrder;
    BodePlotWidget *m_bodePlot = nullptr;
    QStackedWidget *m_analysisPages = nullptr;
    QList<QPushButton *> m_analysisTabs;
    QVector<AnalysisParamBinding> m_analysisParams;
    QLineEdit *m_analysisCurrentFcInput = nullptr;
    QLineEdit *m_analysisSpeedFcInput = nullptr;
    QPushButton *m_analysisRunButton = nullptr;
    QPushButton *m_analysisStopButton = nullptr;
    QLabel *m_analysisStatusLabel = nullptr;
    quint8 m_sweepSeq = 0;
    bool m_sweepRunning = false;
    bool m_analysisPanelInitialized = false;
    int m_sweepMode = 0;
    int m_sweepPointCount = 0;
    bool m_syncingParameterUi = false;
    bool m_parameterPanelInitialized = false;
    bool m_debugPanelsInitialized = false;
    bool m_suppressParamReadyRead = false;
    bool m_firmwareUploadActive = false;
    bool m_paramExchangeActive = false;
    bool m_deferredSetpointZeroPending = false;
    quint64 m_runtimeSetpointResetEpoch = 0;
    quint64 m_statusEventEpoch = 0;
    std::function<void()> m_resetDebugSliderState;
    bool m_statusPollPending = false;
    quint8 m_statusModeSeq = 0;
    quint8 m_statusErrorSeq = 0;
    bool m_statusModeReceived = false;
    bool m_statusErrorReceived = false;
    int m_statusModeValue = 0;
    int m_statusErrorValue = 0;
    int m_topStatusBreathPhase = 0;
    quint8 m_waveProtocolSeq = 0;
    quint8 m_waveStartSeq = 0;
    quint8 m_waveQuerySeq = 0;
    quint16 m_waveExpectedSampleId = 0;
    quint32 m_waveDroppedSamples = 0;
    quint8 m_waveEncoderMask = 0x02;
    bool m_waveRunning = false;
    bool m_waveStartPending = false;
    bool m_waveSegmentStarted = false;
    bool m_waveHaveExpectedSampleId = false;
    bool m_waveAutoScale = true;
    bool m_waveHorizontalZoom = true;
    bool m_waveVerticalZoom = true;
    bool m_waveSyncingTimeRange = false;
    bool m_waveInteractionActive = false;
    bool m_waveAutoScaleDue = true;
    quint32 m_waveSegmentTimestampBaseUs = 0;
    double m_waveElapsedOffset = 0.0;
    double m_waveLastTime = 0.0;
    double m_waveTimeSpan = 5.0;
    qint64 m_waveNextAutoScaleMs = 0;
    QElapsedTimer m_statusPollElapsed;
    QElapsedTimer m_waveAutoScaleElapsed;
    class FirmwareUpdater *m_firmwareUpdater = nullptr;
    AppUpdater *m_appUpdater = nullptr;
    bool m_initialUpdateCheckScheduled = false;
    QWidget *m_versionMiddleSection = nullptr;
    QLabel *m_versionStatusLabel = nullptr;
    QProgressBar *m_versionDownloadProgress = nullptr;
    QPushButton *m_versionPrimaryButton = nullptr;

    QWidget *createRail();
    QWidget *createLeftPanel();
    QWidget *createPlotPanel();
    QWidget *createFirmwarePanel();
    QWidget *createSettingsPanel();
    void loadAppSettings();
    void saveAppSettings();
    void restoreRememberedParameters();
    QString csvExportPath(const QString &fileName) const;
    QWidget *createParameterPanel();
    QWidget *createControlCard();
    QWidget *createAnalysisPanel();
    QWidget *createParameterTable();
    QWidget *createSerialPanel();
    QWidget *createParameterActionPanel();
    QWidget *createTopStatusPanel();
    QPushButton *makeModeButton(const QString &iconPath, bool active = false);
    QPushButton *makeModeTab(const QString &title, QWidget *parent, bool active);
    QPushButton *makeButton(const QString &text, bool primary = false);
    AxisUi createAxis(const QString &title,
                      const QString &unit,
                      const QList<PlotChannel> &channels,
                      const QStringList &defaults,
                      QWidget *parent);

    int enabledChannelCount() const;
    QVector<quint16> selectedWaveChannelIds() const;
    QString waveNameForChannelId(quint16 channelId) const;
    void rebuildWaveChannelRoutes();
    void updateWaveLegends();
    void updateWaveControlStates();
    void updateWaveIconStates();
    void queryWaveCapabilities();
    void startWaveStreaming();
    void stopWaveStreaming(bool sendCommand);
    void clearWaveData();
    void exportWaveCsv();
    void reconfigureWaveStreaming();
    void handleStreamConfigFrame(quint8 seq, quint8 status, const QByteArray &payload);
    void handleStreamDataFrame(const QByteArray &payload);
    void renderPendingWaveSamples();
    void styleApp();
    void updateSerialState(bool connected);
    bool sendParameterWrite(quint16 paramId, float value);
    bool sendParameterWriteConfirmed(quint16 paramId, float value, float *confirmedValue = nullptr);
    bool readParameterValue(quint16 paramId, float *value);
    bool readDeviceStatusBlocking();
    bool sendStatusReadRequest();
    bool consumeStatusPollResponse(const ParamResponse &response);
    bool saveParametersToFlash();
    bool waitForParameterResponse(quint8 seq,
                                  quint8 expectedOp,
                                  int expectedPayloadLen,
                                  bool expectParamId,
                                  quint16 paramId,
                                  float *value,
                                  quint8 *status,
                                  int timeoutMs);
    void processSerialRxBuffer();
    bool writeModeCommand(int mode, float *confirmedMode = nullptr);
    void restoreDefaultParameters();
    void downloadAllParameters();
    void uploadAllParameters();
    void setParameterActionButtonsEnabled(bool enabled);
    void registerParameterUiBinding(const QString &key, QObject *owner, std::function<void(double)> writeUiValue,
                                    std::function<bool(double *)> readUiValue = {});
    bool readParameterUiValueByKey(const QString &key, double *value) const;
    ActiveEncoderTarget activeCalibrationEncoder() const;
    bool checkAndHandleSensorlessMtpaConflict(const QString &changedKey,
                                              double requestedValue,
                                              QWidget *dialogParent);
    void enforceSensorlessMtpaExclusivityAfterLoad(QWidget *dialogParent);
    void syncParameterUiValue(const QString &key, QObject *source, double value);
    void syncParameterUiValueByKey(const QString &key, double value);
    void syncParameterFromDevice(quint16 paramId, const QString &syncKey);
    void syncCalibrationResultsForMode(int completedMode);
    void resetCurrentSpeedSetpoints(bool sendToDevice);
    void flushDeferredSetpointZero();
    void applyDeviceStatus(int mode, int error);
    void updateDebugRunStopState();
    void ensureParameterPanelCreated();
    void ensureDebugPanelsCreated();
    void ensureAnalysisPanelCreated();
    void handleSweepFrame(quint8 op, quint8 seq, quint8 status, const QByteArray &payload);
    void resetSweepUi(bool running, const QString &statusText);
    void startSweep();
    void stopSweep();
    void exportSweepCsv();
    void positionParameterActionPanel();
    void setTopDisplayMode(DebugDisplayMode mode);
    void setTopFault(DebugFault fault);
    void refreshTopStatusUi();
    static QString topDisplayModeText(DebugDisplayMode mode);
    static QColor topDisplayModeColor(DebugDisplayMode mode);
    static QString topFaultText(DebugFault fault);
    void closeSerialPort(bool expectedClose, bool requestMotorDisable = false);
    void handleUnexpectedSerialDisconnect();
    void refreshVersionUpdateUi();
    void handlePrimaryVersionAction();
    void applyDownloadedAppUpdate();
    void updateSettingsNavBadge(bool hasUpdate, const QString &latestVersion = QString());
    void setMode(int index);
};
#endif // MAINWINDOW_H
