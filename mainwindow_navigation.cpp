#include "mainwindow.h"

#include <QApplication>
#include <QCoreApplication>
#include <QEventLoop>
#include <QFrame>
#include <QLayout>
#include <QPushButton>
#include <QScreen>
#include <QStyle>
#include <QTimer>
#include <QVBoxLayout>

#ifdef Q_OS_WIN
#include <atomic>
#include <chrono>
#include <memory>
#include <thread>
#include <windows.h>

namespace {
class StartupPopupSuppressor
{
public:
    StartupPopupSuppressor()
        : m_running(true)
        , m_thread([this]() { run(); })
    {
    }

    ~StartupPopupSuppressor()
    {
        m_running = false;
        if (m_thread.joinable()) {
            m_thread.join();
        }
    }

private:
    static BOOL CALLBACK enumWindowsProc(HWND hwnd, LPARAM lParam)
    {
        auto *self = reinterpret_cast<StartupPopupSuppressor *>(lParam);
        DWORD processId = 0;
        GetWindowThreadProcessId(hwnd, &processId);
        if (processId != GetCurrentProcessId() || !IsWindowVisible(hwnd)) {
            return TRUE;
        }

        wchar_t className[128] = {};
        GetClassNameW(hwnd, className, 128);
        if (wcsstr(className, L"QWindowIcon") == nullptr) {
            return TRUE;
        }

        RECT rect = {};
        if (!GetWindowRect(hwnd, &rect)) {
            return TRUE;
        }

        const int width = rect.right - rect.left;
        const int height = rect.bottom - rect.top;
        if (width > 0 && width <= 320 && height > 0 && height <= 240) {
            SetWindowPos(hwnd,
                         nullptr,
                         -20000,
                         -20000,
                         0,
                         0,
                         SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
            ShowWindow(hwnd, SW_HIDE);
        }
        return TRUE;
    }

    void run()
    {
        while (m_running) {
            EnumWindows(enumWindowsProc, reinterpret_cast<LPARAM>(this));
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }

    std::atomic_bool m_running;
    std::thread m_thread;
};

std::unique_ptr<StartupPopupSuppressor> g_startupPopupSuppressor;

void beginWinStartupPopupSuppression()
{
    if (!g_startupPopupSuppressor) {
        g_startupPopupSuppressor = std::make_unique<StartupPopupSuppressor>();
    }
}

void endWinStartupPopupSuppression()
{
    g_startupPopupSuppressor.reset();
}
}
#endif

void MainWindow::beginStartupPopupSuppression()
{
#ifdef Q_OS_WIN
    beginWinStartupPopupSuppression();
#endif
}

void MainWindow::endStartupPopupSuppression()
{
#ifdef Q_OS_WIN
    endWinStartupPopupSuppression();
#endif
}

QWidget *MainWindow::createRail()
{
    auto *rail = new QFrame(this);
    rail->setObjectName("rail");
    rail->setFixedWidth(56);

    auto *layout = new QVBoxLayout(rail);
    layout->setContentsMargins(0, 0, 0, 12);
    layout->setSpacing(2);

    const QStringList icons = {":/nav_firmware.png", ":/nav_debug.png", ":/nav_config.png", ":/nav_setting.png"};
    const QStringList tips = {
        QStringLiteral("\u56fa\u4ef6"),
        QStringLiteral("\u53c2\u6570"),
        QStringLiteral("\u8c03\u8bd5"),
        QStringLiteral("\u8bbe\u5b9a"),
    };
    for (int i = 0; i < icons.size(); ++i) {
        auto *button = makeModeButton(icons.at(i), i == 0);
        button->setParent(rail);
        button->setToolTip(tips.at(i));
        m_modeButtons.append(button);
        layout->addWidget(button);

        connect(button, &QPushButton::clicked, this, [this, button, i]() {
            for (auto *modeButton : m_modeButtons) {
                modeButton->setProperty("active", modeButton == button);
                modeButton->style()->unpolish(modeButton);
                modeButton->style()->polish(modeButton);
            }
            QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents, 20);
            setMode(i);
        });
    }

    layout->addStretch();
    return rail;
}

QPushButton *MainWindow::makeModeButton(const QString &iconPath, bool active)
{
    auto *button = new QPushButton;
    button->setIcon(QIcon(iconPath));
    button->setIconSize(iconPath.contains("nav_debug") || iconPath.contains("nav_setting")
                            ? QSize(24, 24)
                            : QSize(28, 28));
    button->setProperty("modeButton", true);
    button->setProperty("active", active);
    button->setCursor(Qt::PointingHandCursor);
    button->setFlat(true);
    button->setMinimumSize(55, 48);
    button->setMaximumSize(55, 48);
    return button;
}

QPushButton *MainWindow::makeButton(const QString &text, bool primary)
{
    auto *button = new QPushButton(text);
    button->setProperty("primary", primary);
    button->setCursor(Qt::PointingHandCursor);
    button->setMinimumHeight(30);
    return button;
}

void MainWindow::styleApp()
{
    qApp->setStyleSheet(R"(
        QMainWindow, QWidget {
            background: #f4f7fb;
            color: #111827;
            font-family: "Microsoft YaHei UI", "Segoe UI", sans-serif;
            font-size: 12px;
        }
        #rail {
            background: #ffffff;
            border: none;
            border-right: 1px solid #dce5f1;
            border-radius: 0;
        }
        #topReserve {
            background: #f4f7fb;
            border: none;
            border-bottom: 1px solid #dce5f1;
            border-radius: 0;
        }
        QWidget#topStatusPanel {
            background: transparent;
            border: none;
        }
        QLabel#topStatusIconCaption {
            background: transparent;
            padding: 0;
        }
        QLabel#topStatusValue {
            background: #ffffff;
            border: 1px solid #d7e0ec;
            border-radius: 4px;
            color: #111827;
            padding: 0 6px;
            font-size: 12px;
        }
        QPushButton#topClearFaultButton {
            border: none;
            border-radius: 0;
            background: transparent;
            padding: 0;
            margin: 0;
        }
        QPushButton#topClearFaultButton:hover {
            background: #eef4ff;
        }
        #leftPanel, #card {
            background: #ffffff;
            border: 1px solid #dce5f1;
            border-radius: 8px;
        }
        #parameterPanel {
            background: transparent;
            border: none;
            border-radius: 0;
        }
        #firmwarePanel {
            background: transparent;
            border: none;
            border-radius: 0;
        }
        #firmwareBody {
            background: #ffffff;
            border: 1px solid #d1d5db;
            border-radius: 7px;
        }
        #firmwareListBlock {
            background: transparent;
            border: none;
        }
        #firmwareLoadProgress, #firmwareUploadProgress {
            border: none;
            border-radius: 4px;
            background: #ffffff;
            color: #111827;
            min-height: 26px;
            text-align: center;
            font-weight: 600;
        }
        #firmwareLoadProgress::chunk, #firmwareUploadProgress::chunk {
            background: #111827;
            border-radius: 4px;
        }
        #firmwareListTitle {
            background: transparent;
            color: #111827;
            font-size: 15px;
            font-weight: 700;
            padding: 0;
        }
        QListWidget#firmwareList {
            background: #ffffff;
            border: 1px solid #d1d5db;
            border-radius: 7px;
            padding: 4px;
            outline: none;
        }
        QListWidget#firmwareList::item {
            min-height: 28px;
            margin: 3px 2px;
            padding: 4px 10px 4px 14px;
            border: 1px solid transparent;
            border-radius: 0;
            background: #ffffff;
            color: #111827;
        }
        QListWidget#firmwareList::item:selected {
            background: #ffffff;
            color: #111827;
            border: 1px solid #111827;
            border-left: 7px solid #111827;
            border-radius: 0;
        }
        QPushButton[firmwareIconButton="true"] {
            border: 1px solid #d1d5db;
            border-radius: 4px;
            background: #f3f4f6;
            padding: 0;
        }
        QPushButton[firmwareIconButton="true"]:hover {
            background: #e5e7eb;
        }
        #parameterMenuPanel {
            background: transparent;
            border: none;
            border-right: 1px solid #dce5f1;
            border-radius: 0;
        }
        QPushButton#parameterMenuItem {
            border: 1px solid #d1d5db;
            border-radius: 7px;
            background: #ffffff;
            padding: 10px 14px;
            text-align: left;
            color: #111827;
            font-size: 15px;
        }
        QPushButton#parameterMenuItem:hover {
            background: #ffffff;
            border-color: #bfdbfe;
        }
        QPushButton#parameterMenuItem[active="true"] {
            background: #ffffff;
            border-color: #111827;
        }
        #parameterEditor {
            background: transparent;
        }
        #paramEditLabel {
            color: #111827;
            font-size: 13px;
        }
        QFrame#parameterGroupBox {
            background: transparent;
            border: 1px solid #d7e0ec;
            border-radius: 4px;
        }
        QLabel#parameterGroupTitle {
            background: transparent;
            color: #111827;
            font-size: 13px;
            font-weight: 700;
            padding: 0;
        }
        QLabel#paramFixedValue {
            border: 1px solid #d7e0ec;
            border-radius: 4px;
            background: #ffffff;
            color: #111827;
            padding: 1px 6px;
        }
        QLineEdit#paramEditInput {
            border: none;
            border-radius: 0;
            background: #ffffff;
            padding: 0;
            min-height: 18px;
        }
        QWidget#paramNumericEditor {
            background: transparent;
            border: none;
        }
        QWidget#paramInputFrame {
            border: 1px solid #d7e0ec;
            border-radius: 4px;
            background: #ffffff;
        }
        QLabel#paramInputUnit {
            background: transparent;
            color: #64748b;
            padding: 0;
        }
        QWidget#paramStepButtons {
            background: transparent;
            border: none;
        }
        QPushButton#paramStepButton {
            border: none;
            border-radius: 0;
            background: transparent;
            padding: 0;
            margin: 0;
            text-align: center;
            color: #111827;
            font-size: 9px;
            font-weight: 400;
            min-width: 12px;
            max-width: 12px;
            min-height: 11px;
            max-height: 11px;
        }
        QPushButton#paramStepButton:hover {
            background: #eef4ff;
        }
        QPushButton#paramUploadButton,
        QPushButton#paramExplainButton {
            border: none;
            border-radius: 0;
            background: transparent;
            padding: 0;
            margin: 0;
            min-width: 24px;
            max-width: 24px;
            min-height: 24px;
            max-height: 24px;
        }
        QPushButton#paramUploadButton:hover,
        QPushButton#paramExplainButton:hover {
            background: #eef4ff;
        }
        QScrollArea#debugModeTabScroll, QScrollArea#debugParamScroll {
            background: transparent;
            border: none;
        }
        QScrollArea#debugParamScroll QScrollBar:vertical {
            background: transparent;
            width: 8px;
            margin: 0;
        }
        QScrollArea#debugParamScroll QScrollBar::handle:vertical {
            background: #cbd5e1;
            border-radius: 4px;
            min-height: 24px;
        }
        QScrollArea#debugParamScroll QScrollBar::add-line:vertical,
        QScrollArea#debugParamScroll QScrollBar::sub-line:vertical {
            height: 0;
        }
        QWidget#debugModeTabBar,
        QWidget#debugRunStopPanel,
        QWidget#debugParamRow {
            background: transparent;
            border: none;
        }
        QWidget#debugSetpointPanel {
            background: #ffffff;
            border: none;
        }
        QWidget#debugSetpointPanel QWidget {
            background: #ffffff;
        }
        QWidget#debugParamBox {
            background: #ffffff;
            border: 1px solid #dce5f1;
            border-radius: 6px;
        }
        QWidget#debugParamPage,
        QScrollArea#debugParamScroll QWidget,
        QScrollArea#debugParamScroll > QWidget > QWidget,
        QScrollArea#debugParamScroll > QWidget {
            background: #ffffff;
        }
        QPushButton#debugModeTab {
            border: none;
            border-left: 3px solid transparent;
            border-radius: 0;
            background: #ffffff;
            padding: 0 1px 0 3px;
            color: #111827;
            text-align: left;
            font-size: 10px;
            min-height: 16px;
            max-height: 16px;
        }
        QPushButton#debugModeTab:hover {
            background: #f1f5f9;
            border-left-color: #cbd5e1;
        }
        QPushButton#debugModeTab[active="true"] {
            background: #ffffff;
            border-left-color: #111827;
            font-weight: 600;
        }
        QPushButton#debugModeTabScrollButton,
        QPushButton#debugParamUploadButton,
        QPushButton#debugParamExplainButton,
        QPushButton#debugRunStopButton {
            border: none;
            border-radius: 0;
            background: transparent;
            padding: 0;
            margin: 0;
        }
        QPushButton#debugModeTabScrollButton:hover,
        QPushButton#debugParamUploadButton:hover,
        QPushButton#debugParamExplainButton:hover,
        QPushButton#debugRunStopButton:hover {
            background: #eef4ff;
        }
        QWidget#debugParamChoicePanel {
            background: transparent;
            border: none;
        }
        QLabel#debugParamChoiceIcon {
            background: transparent;
            border: none;
            padding: 0;
            margin: 0;
        }
        QLabel#debugParamLabel {
            background: transparent;
            color: #111827;
            font-size: 12px;
        }
        QWidget#debugParamInputFrame {
            border: 1px solid #d7e0ec;
            border-radius: 4px;
            background: #ffffff;
        }
        QLineEdit#debugParamInput,
        QLineEdit#debugSliderRangeInput,
        QComboBox#debugParamCombo {
            border: none;
            border-radius: 0;
            background: #ffffff;
            padding: 0;
            color: #111827;
            min-height: 18px;
        }
        QComboBox#debugParamCombo::drop-down {
            border: none;
            width: 16px;
        }
        QComboBox#debugParamCombo::down-arrow {
            image: url(:/combo_arrow_down2.png);
            width: 8px;
            height: 8px;
        }
        QLineEdit#debugSliderRangeInput {
            border: 1px solid #d7e0ec;
            border-radius: 4px;
            padding: 1px 4px;
        }
        QLabel#debugParamUnit,
        QLabel#debugSliderUnit {
            background: transparent;
            color: #64748b;
            padding: 0;
            font-size: 11px;
        }
        QSlider#debugSetpointSlider::groove:horizontal {
            height: 3px;
            background: #111827;
        }
        QSlider#debugSetpointSlider {
            background: #ffffff;
        }
        QSlider#debugSetpointSlider::handle:horizontal {
            width: 26px;
            height: 26px;
            margin: -12px 0;
            border: none;
            border-radius: 0;
            background: transparent;
            image: url(:/debug_slider_motor.png);
        }
        QComboBox#paramEditCombo {
            border: 1px solid #d7e0ec;
            border-radius: 4px;
            background: #ffffff;
            padding: 1px 24px 1px 6px;
            min-height: 22px;
            max-height: 24px;
        }
        #serialPanel {
            background: transparent;
            border: none;
            border-radius: 0;
        }
        #sectionTitle {
            font-size: 14px;
            font-weight: 700;
            color: #111827;
        }
        #portHint {
            font-size: 12px;
            font-weight: 400;
            color: #111827;
            padding-right: 10px;
        }
        #muted {
            color: #64748b;
        }
        #cellValue {
            color: #111827;
            font-weight: 600;
        }
        QPushButton {
            border: 1px solid #d7e0ec;
            border-radius: 7px;
            background: #f8fafc;
            padding: 5px 10px;
            color: #1f2937;
        }
        QPushButton:hover {
            background: #eef4ff;
            border-color: #bfdbfe;
        }
        #parameterActionPanel {
            background: transparent;
            border: none;
        }
        QPushButton[primary="true"] {
            background: #2563eb;
            color: #ffffff;
            border-color: #2563eb;
            font-weight: 600;
        }
        QPushButton[modeButton="true"] {
            border: 0;
            border-left: 3px solid transparent;
            border-radius: 0;
            background: transparent;
            padding: 0;
            color: #64748b;
        }
        QPushButton[modeButton="true"]:hover {
            background: #f1f5f9;
            border-left-color: #cbd5e1;
            color: #111827;
        }
        QPushButton[modeButton="true"][active="true"] {
            background: transparent;
            border-left-color: #111827;
        }
        QPushButton[iconConnect="true"] {
            border: none;
            border-radius: 0;
            background: transparent;
            padding: 0;
        }
        QPushButton[iconConnect="true"]:hover {
            background: transparent;
        }
        QPushButton[iconConnect="true"]:disabled {
            background: transparent;
        }
        QToolButton#axisSelector {
            border: 1px solid #d7e0ec;
            border-radius: 7px;
            background: #ffffff;
            padding: 3px 8px;
            color: #334155;
        }
        QMenu {
            background: #ffffff;
            color: #111827;
            border: 1px solid #d7e0ec;
            padding: 4px;
        }
        QMenu::item {
            background: transparent;
            color: #111827;
            padding: 5px 24px 5px 20px;
        }
        QMenu::item:selected {
            background: #eef4ff;
            color: #111827;
        }
        QMenu::item:disabled {
            color: #94a3b8;
        }
        QLabel#limitBadge {
            border-radius: 8px;
            background: #eaf2ff;
            color: #1d4ed8;
            padding: 4px 10px;
            font-weight: 700;
        }
        QLabel#limitBadge[full="true"] {
            background: #fff7ed;
            color: #c2410c;
        }
        QComboBox, QTableWidget {
            border: 1px solid #d7e0ec;
            border-radius: 7px;
            background: #ffffff;
            padding: 4px;
        }
        QComboBox {
            padding: 0 24px 0 6px;
        }
        QComboBox::drop-down {
            subcontrol-origin: padding;
            subcontrol-position: top right;
            width: 22px;
            border: none;
            background: transparent;
            padding-right: 1px;
        }
        QComboBox::down-arrow {
            image: url(:/combo_arrow_down2.png);
            width: 12px;
            height: 12px;
        }
        QHeaderView::section {
            background: #f8fafc;
            border: 0;
            border-bottom: 1px solid #e5edf6;
            padding: 5px;
            color: #64748b;
            font-weight: 600;
        }
        QTableWidget {
            gridline-color: #edf2f7;
            alternate-background-color: #fbfdff;
        }
    )");
}

void MainWindow::ensureParameterPanelCreated()
{
    if (m_parameterPanelInitialized) {
        return;
    }

    QWidget *oldPanel = m_parameterPanel;
    QWidget *newPanel = createParameterPanel();
    newPanel->setVisible(oldPanel ? oldPanel->isVisible() : false);

    if (m_workArea && m_workArea->layout() && oldPanel) {
        auto *layout = qobject_cast<QBoxLayout *>(m_workArea->layout());
        const int index = layout ? layout->indexOf(oldPanel) : -1;
        int stretch = 1;
        if (layout && index >= 0) {
            stretch = layout->stretch(index);
            layout->removeWidget(oldPanel);
            layout->insertWidget(index, newPanel, stretch);
        } else {
            m_workArea->layout()->replaceWidget(oldPanel, newPanel);
        }
        oldPanel->deleteLater();
    }

    m_parameterPanel = newPanel;
    m_parameterPanelInitialized = true;
}

void MainWindow::ensureDebugPanelsCreated()
{
    if (m_debugPanelsInitialized) {
        return;
    }

    QWidget *oldLeftPanel = m_leftPanel;
    QWidget *oldPlotPanel = m_plotPanel;
    QWidget *newLeftPanel = createLeftPanel();
    QWidget *newPlotPanel = createPlotPanel();

    newLeftPanel->setVisible(oldLeftPanel ? oldLeftPanel->isVisible() : false);
    newPlotPanel->setVisible(oldPlotPanel ? oldPlotPanel->isVisible() : false);

    if (m_workArea && m_workArea->layout()) {
        auto *layout = qobject_cast<QBoxLayout *>(m_workArea->layout());
        if (oldLeftPanel) {
            const int index = layout ? layout->indexOf(oldLeftPanel) : -1;
            int stretch = 1;
            if (layout && index >= 0) {
                stretch = layout->stretch(index);
                layout->removeWidget(oldLeftPanel);
                layout->insertWidget(index, newLeftPanel, stretch);
            } else {
                m_workArea->layout()->replaceWidget(oldLeftPanel, newLeftPanel);
            }
            oldLeftPanel->deleteLater();
        }
        if (oldPlotPanel) {
            const int index = layout ? layout->indexOf(oldPlotPanel) : -1;
            int stretch = 2;
            if (layout && index >= 0) {
                stretch = layout->stretch(index);
                layout->removeWidget(oldPlotPanel);
                layout->insertWidget(index, newPlotPanel, stretch);
            } else {
                m_workArea->layout()->replaceWidget(oldPlotPanel, newPlotPanel);
            }
            oldPlotPanel->deleteLater();
        }
    }

    m_leftPanel = newLeftPanel;
    m_plotPanel = newPlotPanel;
    m_debugPanelsInitialized = true;
    updateChannelAvailability();
}

void MainWindow::preloadDeferredPages()
{
    const bool hiddenStartupPreload = !isVisible();
#ifdef Q_OS_WIN
    if (hiddenStartupPreload) {
        beginWinStartupPopupSuppression();
    }
#endif

    const QPoint originalPos = pos();
    if (hiddenStartupPreload) {
        move(-10000, -10000);
    }

    const bool wasUpdatesEnabled = updatesEnabled();
    setUpdatesEnabled(false);
    ensureParameterPanelCreated();
    ensureDebugPanelsCreated();
    setMode(0);
    setUpdatesEnabled(wasUpdatesEnabled);

    if (hiddenStartupPreload) {
        if (auto *targetScreen = screen()) {
            const QRect area = targetScreen->availableGeometry();
            move(area.center() - rect().center());
        } else {
            move(originalPos);
        }
#ifdef Q_OS_WIN
        QTimer::singleShot(1800, this, []() {
            endWinStartupPopupSuppression();
        });
#endif
    }
}

void MainWindow::preloadDeferredPagesAsync(std::function<void()> finished)
{
    const bool hiddenStartupPreload = !isVisible();
#ifdef Q_OS_WIN
    if (hiddenStartupPreload) {
        beginWinStartupPopupSuppression();
    }
#endif

    const QPoint originalPos = pos();
    if (hiddenStartupPreload) {
        move(-10000, -10000);
    }

    const bool wasUpdatesEnabled = updatesEnabled();
    if (hiddenStartupPreload) {
        setUpdatesEnabled(false);
    }

    auto finishPreload = [this, hiddenStartupPreload, originalPos, wasUpdatesEnabled, finished = std::move(finished)]() mutable {
        if (hiddenStartupPreload) {
            setMode(0);
            setUpdatesEnabled(wasUpdatesEnabled);
        }

        if (hiddenStartupPreload) {
            if (auto *targetScreen = screen()) {
                const QRect area = targetScreen->availableGeometry();
                move(area.center() - rect().center());
            } else {
                move(originalPos);
            }
        }

        QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents, 20);
        if (finished) {
            finished();
        }
    };

    QTimer::singleShot(0, this, [this, finishPreload = std::move(finishPreload)]() mutable {
        ensureParameterPanelCreated();
        QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents, 20);

        QTimer::singleShot(160, this, [this, finishPreload = std::move(finishPreload)]() mutable {
            ensureDebugPanelsCreated();
            QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents, 20);
            finishPreload();
        });
    });
}

void MainWindow::setMode(int index)
{
    const bool firmwareMode = (index == 0);
    const bool debugMode = (index == 2);
    const bool parameterMode = (index == 1);
    if (parameterMode) {
        ensureParameterPanelCreated();
    }
    if (debugMode) {
        ensureDebugPanelsCreated();
    }
    if (m_leftPanel) {
        m_leftPanel->setVisible(debugMode);
    }
    if (m_plotPanel) {
        m_plotPanel->setVisible(debugMode);
    }
    if (m_firmwarePanel) {
        m_firmwarePanel->setVisible(firmwareMode);
    }
    if (m_parameterPanel) {
        m_parameterPanel->setVisible(parameterMode);
    }
    if (m_emptyPanel) {
        m_emptyPanel->setVisible(!firmwareMode && !parameterMode && !debugMode);
    }
    positionParameterActionPanel();
}
