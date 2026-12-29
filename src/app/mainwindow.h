#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include "bodeplot.h"
#include "devicesession.h"
#include "mathchannel.h"
#include "gainproposal.h"
#include <QJsonObject>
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
#include <QMap>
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

class QVBoxLayout;
class QHBoxLayout;
class QCloseEvent;
class QProgressBar;
class AppUpdater;
class OnboardingOverlay;

class MainWindow : public QMainWindow
{
    Q_OBJECT
    friend class SettingsIntegrationTest;
    friend class SetpointSafetyTest;
    friend class HiDpiIconTest;
    friend class AiIntegrationTest;
    friend class DemoIntegrationTest;

public:
    MainWindow(QWidget *parent = nullptr);
    MainWindow(QWidget *parent, QIODevice *transport);
    ~MainWindow() override;
    void startDemo();
    void preloadDeferredPages();

signals:
    void switchDeviceRequested();


protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void closeEvent(QCloseEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private slots:
    void refreshPorts();
    void toggleSerial();
    void handleSerialError(QSerialPort::SerialPortError error);
    void updateChannelAvailability();
    void importLatestFirmware();
    void importLocalFirmware();
    void uploadSelectedFirmware();
    void cancelFirmwareUpload();
    void onFirmwareProgressChanged(int percent, const QString &status);
    void refreshFirmwareUiState();

private:
    void scheduleSweepDisable();
    bool m_sweepDisablePending = false;
    bool checkRunConditions(quint64 generation, quint64 epoch);
    QString startStateError(quint64 connection, quint64 epoch) const;
    QString startMotorMode(int targetMode, quint64 connection, bool forSweep);
    static QString startFaultText(int fault);
    static QString startReplyText(DeviceSession::Reply reply);
    static QString startFieldName(quint16 id);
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
        AnticoggingCalibration,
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
    bool m_demo = false;
    DeviceSession m_device;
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
    QLabel *m_portHintLabel = nullptr;
    QWidget *m_serialPanel = nullptr;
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
    bool m_debugRunLocked = false;
    // Last calibration mode (4 = Calib_Motor_R_L_Flux, 5 = Calib_EncoderOffset,
    // 6 = Calib_Anticogging) observed from the device. The firmware leaves a
    // calibration through the transient Save_Param mode before Motor_Disable,
    // so the host cannot rely on the immediately preceding mode alone to decide
    // that calibration finished.
    int m_lastCalibrationMode = 0;
    QListWidget *m_firmwareList = nullptr;
    QWidget *m_firmwareItemsContainer = nullptr;
    QLabel *m_firmwareVerifyBadge = nullptr;
    QLabel *m_firmwareTargetValue = nullptr;
    QLabel *m_firmwareBaseAddrValue = nullptr;
    QLabel *m_firmwareSizeValue = nullptr;
    QLabel *m_firmwareCrcValue = nullptr;
    QLabel *m_firmwareVectorValue = nullptr;
    QLabel *m_firmwareDeviceBadge = nullptr;
    QWidget *m_firmwareStepper = nullptr;
    QProgressBar *m_firmwareUploadProgress = nullptr;
    QLabel *m_firmwareStatusLabel = nullptr;
    QLabel *m_firmwarePercentLabel = nullptr;
    QPushButton *m_firmwareImportButton = nullptr;
    QPushButton *m_firmwareDownloadLatestButton = nullptr;
    QPushButton *m_firmwareUploadButton = nullptr;
    QPushButton *m_firmwareCancelButton = nullptr;
    QString m_selectedFirmwarePath;
    bool m_selectedFirmwareValid = false;
    QAbstractButton *m_paramDefaultButton = nullptr;
    QAbstractButton *m_paramDownloadAllButton = nullptr;
    QAbstractButton *m_paramUploadAllButton = nullptr;
    QVector<ParameterBinding> m_parameterBindings;
    struct ExtraDefault {
        QString key;
        double value;
    };
    QMap<quint16, ExtraDefault> m_extraDefaults;
    bool m_defaultsPendingSave = false;
    QVector<ParameterUiBinding> m_parameterUiBindings;
    QVector<WaveChannelRoute> m_waveActiveChannelRoutes;
    QStringList m_waveSelectionOrder;
    BodePlotWidget *m_bodePlot = nullptr;
    QStackedWidget *m_analysisPages = nullptr;
    QList<QPushButton *> m_analysisTabs;
    QVector<AnalysisParamBinding> m_analysisParams;
    struct AnalysisResults {
        QLineEdit *fc = nullptr;
        QLineEdit *bandwidth = nullptr;
        QLineEdit *pm = nullptr;
    } m_analysisResults[2];
    bool m_analysisCurrentAxisId = true;
    QPushButton *m_analysisRunButton = nullptr;
    QPushButton *m_analysisStopButton = nullptr;
    QLabel *m_analysisStatusLabel = nullptr;
    bool m_sweepRunning = false;
    bool m_analysisPanelInitialized = false;
    int m_sweepMode = 0;
    int m_sweepPointCount = 0;
    QString m_sweepStartError;
    bool m_syncingParameterUi = false;
    bool m_parameterPanelInitialized = false;
    bool m_debugPanelsInitialized = false;
    bool m_firmwareUploadActive = false;
    quint64 m_runtimeSetpointResetEpoch = 0;
    std::function<void()> m_resetDebugSliderState;
    std::function<void()> m_restoreDebugRange;
    int m_topStatusBreathPhase = 0;
    bool m_waveAutoScale = true;
    bool m_waveHorizontalZoom = true;
    bool m_waveVerticalZoom = true;
    bool m_waveSyncingTimeRange = false;
    bool m_waveInteractionActive = false;
    bool m_waveAutoScaleDue = true;
    double m_waveTimeSpan = 5.0;
    qint64 m_waveNextAutoScaleMs = 0;
    QElapsedTimer m_waveAutoScaleElapsed;
    class FirmwareUpdater *m_firmwareUpdater = nullptr;
    AppUpdater *m_appUpdater = nullptr;
    bool m_initialUpdateCheckScheduled = false;
    QWidget *m_aiSettingsCard = nullptr;
    QWidget *m_versionCard = nullptr;
    QWidget *m_versionMiddleSection = nullptr;
    QLabel *m_versionStatusLabel = nullptr;
    QProgressBar *m_versionDownloadProgress = nullptr;
    QPushButton *m_versionPrimaryButton = nullptr;
    OnboardingOverlay *m_onboardingOverlay = nullptr;
    int m_currentModeIndex = 0;
    int m_onboardingReturnMode = 0;
    int m_completedOnboardingVersion = 0;
    bool m_initialOnboardingScheduled = false;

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
    void onWaveConfiguration(bool encoderMaskChanged);
    void renderWaveSamples(const QVector<WaveformStream::Sample> &samples);
    void styleApp();
    void updateSerialState(bool connected);
    void restoreDefaultParameters();
    void registerExtraDefault(quint16 paramId, const QString &key);
    void downloadAllParameters();
    void uploadAllParameters();
    void finishDeviceConnection();
    bool readDeviceParameters(bool onConnect);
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
    void onDeviceStatus(int mode, int error, int previousMode, int previousError);
    void updateDebugRunStopState();
    void ensureParameterPanelCreated();
    void ensureDebugPanelsCreated();
    void ensureAnalysisPanelCreated();
    void onSweepConfigured(quint8 status, const VectorLinkProtocol::SweepStatus &info);
    void onSweepPointReceived(const VectorLinkProtocol::SweepPoint &point);
    void onSweepFinished(const VectorLinkProtocol::SweepDone &done);
    void updateAnalysisCurrentAxisState();
    QString calibrationStartConfirmPrompt(int debugTabIndex) const;
    QString sweepStartConfirmPrompt(int page) const;
    void resetSweepUi(bool running, const QString &statusText);
    void startSweep(bool confirmedByOperator=false);
    QJsonObject requestModeValue(const QString &mode, const QString &field, double value);
    QJsonObject requestRun(const QString &mode);
    std::function<bool()> m_runGuard;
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
    void selectNavigationMode(int index);
    void startOnboardingTour(bool manualTrigger = false);
    void setMode(int index);

    QVector<MathChannel> m_math;
    WaveSelection m_selection;
    QHash<QString, quint16> mathVariables() const;
    QVector<quint16> availableSources() const;
    WaveSelection waveSelection(int limit) const;
    void loadMathChannels();
    void saveMathChannels();
    void buildMathMenu(int axis);
    void editMathChannel(int axis, QString key = {});
    void editFixedChannel(int axis, int channel);
    void applyFixedStyle(int axis, int channel, const QString &label, const QColor &color);
    QJsonObject controlTool(const QString &name,const QJsonObject &args);
    QJsonObject telemetry(const QStringList &keys,int duration);
    QJsonObject editChannelTool(const QString &name,const QJsonObject &args);
    QElapsedTimer m_sampleAge;
    quint64 m_sampleSession = 0;
    double m_sessionStart = 0;
    void replaceMathChannel(const QString &key, const MathChannel *replacement);
    QString waveUnit(int axis, const PlotChannel &channel) const;

    bool m_aiEnabled = false;
    bool m_aiExpanded = false;
    bool m_aiBusy = false;
    class McpServer *m_mcp = nullptr;
    class QScrollArea *m_workScroll = nullptr;
    QWidget *m_aiDock = nullptr;
    QWidget *m_aiPanel = nullptr;
    QPushButton *m_aiIcon = nullptr;
    QLabel *m_aiStatus = nullptr;
    QLabel *m_aiPanelStatus = nullptr;
    class QTextEdit *m_aiDiagnostics = nullptr;
    class QTextEdit *m_aiHistory = nullptr;
    QVBoxLayout *m_aiList = nullptr;
    class QVariantAnimation *m_aiMotion = nullptr;
    QHash<quint16, GainProposal> m_proposals;
    QStringList m_diagnostics, m_aiLog;
    void setAiEnabled(bool enabled);
    void updateAiDock(bool animate = false, bool tourPreview = false);
    void createAiPanel();
    QComboBox *createPermissionSelector(const QString &name);
    QPushButton *createDisconnectAction();
    void changeAiPermission(int level);
    QComboBox *m_settingsPermission = nullptr;
    QComboBox *m_panelPermission = nullptr;
    QPushButton *m_aiDisconnect = nullptr;
    QLabel *m_aiResult = nullptr;
    QLabel *m_aiResultMeta = nullptr;
    QPushButton *m_clearAiLog = nullptr;
    QString m_lastAiResult;
    bool m_aiResultIsProbe = false;
    bool m_aiWasConnected = false;
    void recordAiResult(const QString &tool, const QJsonObject &args, const QJsonObject &result);
    void refreshAiStatus();
    void refreshAiFeedback();
    void refreshAiProposals();
    void addAiEntry(const QString &entry, bool diagnosis = false);
    void bindGainEditors(QWidget *root);
    void acceptGain(quint16 id);
    void invalidateGain(int id);
    void locateGain(quint16 id);
    QJsonObject callAiTool(const QString &name, const QJsonObject &args);
    QJsonObject queryWaveform(const QJsonObject &args);

};
#endif // MAINWINDOW_H
