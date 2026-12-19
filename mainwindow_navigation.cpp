#include "mainwindow.h"
#include "pilltooltip.h"
#include "uiiconutils.h"

#include <QApplication>
#include <QCoreApplication>
#include <QEventLoop>
#include <QFrame>
#include <QFontMetrics>
#include <QLayout>
#include <QPainter>
#include <QPushButton>
#include <QStyle>
#include <QVBoxLayout>

QPushButton *MainWindow::makeModeTab(const QString &title, QWidget *parent, bool active)
{
    auto *tab = new QPushButton(title, parent);
    tab->setObjectName("debugModeTab");
    tab->setProperty("active", active);
    tab->setToolTip(title);
    tab->setCursor(Qt::PointingHandCursor);
    tab->setFocusPolicy(Qt::NoFocus);
    tab->setFlat(true);
    tab->setFixedHeight(24);
    tab->setIcon(UiIconUtils::icon(QStringLiteral(":/debug_mode.png"),
                                  QSize(12, 12), QSize(10, 10)));
    tab->setIconSize(QSize(12, 12));
    tab->ensurePolished();

    // Reserve the selected font's width as well, so switching tabs cannot
    // truncate a title when the stylesheet makes it semibold.
    QFont selectedFont = tab->font();
    selectedFont.setWeight(QFont::DemiBold);
    const int textWidth = qMax(tab->fontMetrics().horizontalAdvance(title),
                               QFontMetrics(selectedFont).horizontalAdvance(title));
    tab->setFixedWidth(textWidth + 36); // icon, gap, border and padding
    return tab;
}

QWidget *MainWindow::createRail()
{
    auto *rail = new QFrame(this);
    rail->setObjectName("rail");
    rail->setFixedWidth(56);

    auto *layout = new QVBoxLayout(rail);
    layout->setContentsMargins(0, 0, 0, 12);
    layout->setSpacing(2);

    const QStringList icons = {":/nav_firmware.png", ":/nav_debug.png", ":/nav_config.png",
                               ":/nav_analyze.png", ":/nav_setting.png"};
    const QStringList tips = {
        QStringLiteral("\u56fa\u4ef6"),
        QStringLiteral("\u53c2\u6570"),
        QStringLiteral("\u8c03\u8bd5"),
        QStringLiteral("\u5206\u6790"),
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
    const QSize iconSize = iconPath.contains("nav_debug") || iconPath.contains("nav_setting") ||
                                   iconPath.contains("nav_analyze")
                               ? QSize(24, 24)
                               : QSize(28, 28);
    button->setIcon(UiIconUtils::icon(iconPath, iconSize, iconSize));
    button->setIconSize(iconSize);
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
    PillToolTip::install(qApp);
    qApp->setStyleSheet(R"(
        QMainWindow, QWidget {
            background: #ffffff;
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
            background: transparent;
        }
        #leftPanel {
            background: transparent;
            border: none;
            border-radius: 0;
        }
        #card {
            background: #ffffff;
            border: 1px solid #d1d5db;
            border-radius: 7px;
        }
        #parameterPanel {
            background: transparent;
            border: none;
            border-radius: 0;
        }
        #analysisPanel {
            background: transparent;
            border: none;
            border-radius: 0;
        }
        #firmwarePanel {
            background: #ffffff;
            border: none;
            border-radius: 0;
        }
        QFrame#firmwareCard {
            background: #ffffff;
            border: 1px solid #e7e7e7;
            border-radius: 14px;
        }
        QFrame#firmwareDivider {
            background: #eeeeee;
            border: none;
            min-height: 1px;
            max-height: 1px;
        }
        QLabel#firmwareSectionTitle {
            background: transparent;
            color: #202020;
            font-size: 15px;
            font-weight: 600;
            padding-left: 3px;
        }
        QLabel#firmwareFieldLabel {
            background: transparent;
            color: #737373;
            font-size: 12px;
        }
        QLabel#firmwareFieldValue {
            background: transparent;
            color: #202020;
            font-size: 13px;
            font-weight: 500;
        }
        QLabel#firmwareFieldValue[tone="error"] {
            color: #b91c1c;
            font-weight: 400;
        }
        QLabel#firmwareVerifyBadge,
        QLabel#firmwareDeviceBadge {
            border-radius: 9px;
            padding: 3px 10px;
            font-size: 12px;
            font-weight: 500;
            background: #f3f3f3;
            color: #626262;
        }
        QLabel#firmwareVerifyBadge[state="ok"],
        QLabel#firmwareDeviceBadge[state="ok"] {
            background: #e2f6e9;
            color: #205f42;
        }
        QLabel#firmwareVerifyBadge[state="error"] {
            background: #fef2f2;
            color: #b91c1c;
        }
        QPushButton#firmwareIconAction {
            background: transparent;
            border: none;
            border-radius: 8px;
            padding: 0;
        }
        QPushButton#firmwareIconAction:hover {
            background: #f2f2f2;
        }
        QPushButton#firmwareIconAction:disabled {
            background: transparent;
        }
        QPushButton#firmwareRowRemove {
            background: transparent;
            border: none;
            border-radius: 6px;
            padding: 0;
        }
        QPushButton#firmwareRowRemove:hover {
            background: #e9e9e9;
        }
        QFrame#firmwareItemRow {
            background: transparent;
            border: none;
            border-radius: 10px;
        }
        QFrame#firmwareItemRow:hover {
            background: #f8f8f8;
        }
        QFrame#firmwareItemRow[selected="true"] {
            background: #f4f4f5;
        }
        QLabel#firmwareItemTitle {
            background: transparent;
            color: #1c1c1c;
            font-size: 13px;
            font-weight: 500;
        }
        QLabel#firmwareItemSub {
            background: transparent;
            color: #737373;
            font-size: 11px;
        }
        QLabel#firmwareItemSub[tone="error"] {
            color: #b91c1c;
        }
        QLabel#firmwareItemTag {
            background: #ebebec;
            color: #52525b;
            border-radius: 7px;
            padding: 2px 8px;
            font-size: 11px;
            font-weight: 500;
        }
        QLabel#firmwareItemTag[kind="local"] {
            background: #eef2ff;
            color: #3730a3;
        }
        QLabel#firmwareStatusLabel {
            background: transparent;
            color: #303030;
            font-size: 12px;
        }
        QLabel#firmwareStatusLabel[tone="muted"] {
            color: #737373;
        }
        QLabel#firmwareStatusLabel[tone="ok"] {
            color: #205f42;
        }
        QLabel#firmwareStatusLabel[tone="error"] {
            color: #b91c1c;
        }
        QLabel#firmwarePercentLabel {
            background: transparent;
            color: #52525b;
            font-size: 12px;
            font-weight: 600;
        }
        QProgressBar#firmwareSlimProgress {
            border: none;
            border-radius: 3px;
            background: #eeeeee;
            min-height: 6px;
            max-height: 6px;
        }
        QProgressBar#firmwareSlimProgress::chunk {
            background: #212121;
            border-radius: 3px;
        }
        QProgressBar#firmwareSlimProgress[tone="ok"]::chunk {
            background: #205f42;
        }
        QProgressBar#firmwareSlimProgress[tone="error"]::chunk {
            background: #dc2626;
        }
        QPushButton#firmwareFlashBtn {
            background: #212121;
            color: #ffffff;
            border: none;
            border-radius: 9px;
            padding: 0 16px;
            font-size: 13px;
            font-weight: 600;
            min-height: 34px;
            max-height: 34px;
        }
        QPushButton#firmwareFlashBtn:hover {
            background: #3f3f46;
        }
        QPushButton#firmwareFlashBtn:disabled {
            background: #e5e7eb;
            color: #9ca3af;
        }
        QPushButton#firmwareStopBtn {
            background: #f3f3f3;
            border: none;
            border-radius: 9px;
            padding: 0;
            min-width: 34px;
            max-width: 34px;
            min-height: 34px;
            max-height: 34px;
        }
        QPushButton#firmwareStopBtn:hover {
            background: #e6e6e6;
        }
        QPushButton#firmwareStopBtn:disabled {
            background: #f7f7f7;
        }
        QLabel#firmwareNoticeLabel {
            background: transparent;
            color: #818184;
            font-size: 12px;
            padding-left: 3px;
        }
        QScrollArea#aiScroll QScrollBar:vertical, QScrollArea#settingsScroll QScrollBar:vertical,
        QScrollArea#firmwareScroll QScrollBar:vertical {
            background: transparent; width: 8px; margin: 1px;
        }
        QScrollArea#aiScroll QScrollBar::handle:vertical, QScrollArea#settingsScroll QScrollBar::handle:vertical,
        QScrollArea#firmwareScroll QScrollBar::handle:vertical {
            background: #d6d6d6; min-height: 32px; border-radius: 3px;
        }
        QScrollArea#aiScroll QScrollBar::handle:vertical:hover, QScrollArea#settingsScroll QScrollBar::handle:vertical:hover,
        QScrollArea#firmwareScroll QScrollBar::handle:vertical:hover {
            background: #a2a2a2;
        }
        QScrollArea#aiScroll QScrollBar::add-line:vertical, QScrollArea#aiScroll QScrollBar::sub-line:vertical,
        QScrollArea#settingsScroll QScrollBar::add-line:vertical, QScrollArea#settingsScroll QScrollBar::sub-line:vertical,
        QScrollArea#firmwareScroll QScrollBar::add-line:vertical, QScrollArea#firmwareScroll QScrollBar::sub-line:vertical {
            height: 0; border: none; background: transparent;
        }
        QScrollArea#aiScroll QScrollBar::add-page:vertical, QScrollArea#aiScroll QScrollBar::sub-page:vertical,
        QScrollArea#settingsScroll QScrollBar::add-page:vertical, QScrollArea#settingsScroll QScrollBar::sub-page:vertical,
        QScrollArea#firmwareScroll QScrollBar::add-page:vertical, QScrollArea#firmwareScroll QScrollBar::sub-page:vertical {
            background: transparent;
        }
        QFrame#settingsGroupBox, QFrame#versionUpdateCard {
            background: white; border: 1px solid #e7e7e7; border-radius: 14px;
        }
        QFrame#settingsDivider { background:#eeeeee; border:none; }
        QLabel#settingsGroupTitle {
            background: transparent; color: #202020; font-size: 15px; font-weight: 600; padding-left: 3px;
        }
        QLabel#settingsItemLabel, QLabel#settingsVersionValue {
            background: transparent; color: #252525; font-size: 13px;
        }
        QLineEdit#settingsDirectoryInput {
            background: transparent; color: #686868; border: none; padding: 0 6px;
        }
        QPushButton#settingsBrowseButton, QPushButton#installPrompt {
            background: #f3f3f3; border: none; border-radius: 9px; color: #262626; padding: 0 13px;
        }
        QPushButton#settingsBrowseButton:hover { background: #e9e9e9; }
        QPushButton#installPrompt { background: #212121; color: white; }
        QPushButton#installPrompt:hover { background: #414141; }
        QFrame#versionCardDivider {
            background: #eeeeee;
            border: none;
            min-height: 1px;
            max-height: 1px;
        }
        QLabel#versionAppTitle {
            background: transparent;
            color: #202020;
            font-size: 15px;
            font-weight: 700;
        }
        QLabel#versionCurrentSubtitle {
            background: transparent;
            color: #737373;
            font-size: 12px;
        }
        QLabel#versionStatusLabel {
            background: transparent;
            color: #303030;
            font-size: 13px;
        }
        QLabel#versionStatusLabel[statusTone="muted"] {
            color: #737373;
        }
        QLabel#versionStatusLabel[statusTone="error"] {
            color: #dc2626;
        }
        QLabel#versionStatusLabel[statusTone="success"] {
            color: #15803d;
        }
        QPushButton#versionPrimaryActionBtn {
            background: #ffffff;
            border: 1px solid #e3e3e3;
            border-radius: 7px;
            color: #303030;
            font-size: 12px;
            font-weight: 600;
            padding: 6px 14px;
            min-height: 20px;
        }
        QPushButton#versionPrimaryActionBtn:hover {
            background: #f5f5f5;
            border-color: #999999;
        }
        QPushButton#versionPrimaryActionBtn:disabled {
            background: #f5f5f5;
            border-color: transparent;
            color: #999999;
        }
        QPushButton#versionPrimaryActionBtn[cta="orange"] {
            background: #242424;
            border: 1px solid #242424;
            color: #ffffff;
            font-size: 13px;
            font-weight: 600;
            padding: 6px 16px;
        }
        QPushButton#versionPrimaryActionBtn[cta="orange"]:hover {
            background: #404040;
            border-color: #404040;
        }
        QPushButton#versionLinkPillBtn {
            background: #ffffff;
            border: 1px solid transparent;
            border-radius: 6px;
            color: #303030;
            font-size: 12px;
            padding: 4px 12px;
            min-height: 20px;
        }
        QPushButton#versionLinkPillBtn:hover {
            background: #f5f5f5;
            border-color: transparent;
        }
        QProgressBar#versionDownloadProgress {
            border: none;
            border-radius: 3px;
            background: #f1f5f9;
            min-height: 6px;
            max-height: 6px;
        }
        QProgressBar#versionDownloadProgress::chunk {
            background: #f06a14;
            border-radius: 3px;
        }
        #parameterMenuPanel {
            background: transparent;
            border: none;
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
            background: transparent;
            border-color: #1E503C;
        }
        QPushButton#parameterMenuItem[active="true"] {
            background: #ffffff;
            border-color: #111827;
        }
        #parameterEditorFrame {
            background: #ffffff;
            border: 1px solid #d1d5db;
            border-radius: 7px;
        }
        #parameterEditor {
            background: transparent;
            border: none;
            border-radius: 0;
        }
        #parameterEditorPage {
            background: #ffffff;
            border: none;
        }
        #paramEditLabel {
            color: #111827;
            font-size: 13px;
            background: #ffffff;
        }
        QWidget#parameterGroupSection {
            background: #ffffff;
            border: none;
        }
        QFrame#parameterGroupBox {
            background: #ffffff;
            border: 1px solid #d1d5db;
            border-radius: 7px;
        }
        QLabel#parameterGroupTitle {
            background: #ffffff;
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
        QLabel#paramFixedValue[editable="false"] {
            color: #94a3b8;
        }
        QLineEdit#paramEditInput {
            border: none;
            border-radius: 0;
            background: transparent;
            padding: 0;
            min-height: 18px;
        }
        QLineEdit#paramEditInput[editable="false"] {
            color: #94a3b8;
        }
        QWidget#paramNumericEditor {
            background: transparent;
            border: none;
        }
        QWidget#paramComboEditor,
        QWidget#paramFixedEditor,
        QWidget#paramBinaryChoiceEditor,
        QWidget#paramBinaryChoicePanel,
        QWidget#paramStepButtons,
        QPushButton#paramStepButton,
        QPushButton#paramUploadButton,
        QPushButton#paramExplainButton,
        QLabel#paramBinaryChoiceIcon,
        QLabel#paramInputUnit {
            background: transparent;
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
            background: transparent;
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
            background: transparent;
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
            border: 1px solid #d1d5db;
            border-radius: 7px;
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
            font-family: "Segoe UI";
            font-size: 12px;
            font-weight: 400;
            min-height: 24px;
            max-height: 24px;
        }
        QPushButton#debugModeTab:hover {
            background: transparent;
            border-left-color: #cbd5e1;
        }
        QPushButton#debugModeTab[active="true"] {
            background: #ffffff;
            border-left-color: #111827;
            font-weight: 600;
        }
        QPushButton#debugModeTabScrollButton,
        QPushButton#debugParamZeroButton,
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
        QPushButton#debugParamZeroButton:hover,
        QPushButton#debugParamUploadButton:hover,
        QPushButton#debugParamExplainButton:hover {
            background: transparent;
        }
        QPushButton#debugRunStopButton:disabled {
            background: transparent;
        }
        QToolButton#bodeCursorButton {
            border: none;
            border-radius: 0;
            background: transparent;
            padding: 0;
            margin: 0;
        }
        QToolButton#bodeCursorButton:hover,
        QToolButton#bodeCursorButton:checked,
        QToolButton#bodeCursorButton:pressed {
            background: transparent;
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
        QLabel#debugEncoderSourceLabel {
            background: transparent;
            color: #94a3b8;
            font-size: 12px;
        }
        QLabel#debugEncoderSourceLabel[active="true"] {
            color: #111827;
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
        QLineEdit#debugParamInput[editable="false"],
        QLineEdit#debugParamInput:disabled,
        QComboBox#debugParamCombo[editable="false"],
        QComboBox#debugParamCombo:disabled {
            color: #94a3b8;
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
            image: url(:/debug_slider_motor_padded.png);
        }
        QComboBox#paramEditCombo, QComboBox#portCombo {
            border: 1px solid #dedfe1;
            border-radius: 6px;
            color: #252525;
        }
        QComboBox#paramEditCombo:hover:enabled, QComboBox#portCombo:hover:enabled {
            border-color: #bcbec2;
        }
        QComboBox#paramEditCombo {
            background: #ffffff;
            padding: 1px 24px 1px 6px;
            min-height: 22px;
            max-height: 24px;
        }
        QComboBox#paramEditCombo[editable="false"],
        QComboBox#paramEditCombo:disabled {
            color: #94a3b8;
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
            background: transparent;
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
            background: transparent;
            border-color: #1E503C;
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
            background: transparent;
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
            combobox-popup: 0;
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
    bindGainEditors(m_parameterPanel);
    m_parameterPanelInitialized = true;
}

void MainWindow::ensureDebugPanelsCreated()
{
    if (m_debugPanelsInitialized) {
        return;
    }
    ensureParameterPanelCreated();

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
        if (layout) {
            // Keep the fixed-width debug controls at their preferred size and
            // let the waveform panel consume the remaining width. Retaining
            // the placeholder's 1:2 stretch ratio overflows on high-DPI or
            // narrower screens because the controls have a 500 px minimum.
            layout->setStretch(layout->indexOf(newLeftPanel), 0);
            layout->setStretch(layout->indexOf(newPlotPanel), 1);
        }
    }

    m_leftPanel = newLeftPanel;
    m_plotPanel = newPlotPanel;
    bindGainEditors(m_leftPanel);
    m_debugPanelsInitialized = true;
    updateChannelAvailability();
}

void MainWindow::preloadDeferredPages()
{
    const bool wasUpdatesEnabled = updatesEnabled();
    setUpdatesEnabled(false);
    ensureParameterPanelCreated();
    ensureDebugPanelsCreated();
    ensureAnalysisPanelCreated();
    restoreRememberedParameters();
    setMode(0);
    setUpdatesEnabled(wasUpdatesEnabled);
}

void MainWindow::selectNavigationMode(int index)
{
    if (index < 0 || index >= m_modeButtons.size()) {
        return;
    }
    for (int i = 0; i < m_modeButtons.size(); ++i) {
        QPushButton *modeButton = m_modeButtons.at(i);
        if (!modeButton) {
            continue;
        }
        const bool shouldBeActive = (i == index);
        if (modeButton->property("active").toBool() != shouldBeActive) {
            modeButton->setProperty("active", shouldBeActive);
            modeButton->style()->unpolish(modeButton);
            modeButton->style()->polish(modeButton);
        }
    }
    setMode(index);
}

void MainWindow::setMode(int index)
{
    m_currentModeIndex = index;
    const bool firmwareMode = (index == 0);
    const bool debugMode = (index == 2);
    const bool parameterMode = (index == 1);
    const bool analysisMode = (index == 3);
    if (parameterMode) {
        ensureParameterPanelCreated();
    }
    if (debugMode) {
        ensureDebugPanelsCreated();
    }
    if (analysisMode) {
        ensureAnalysisPanelCreated();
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
    if (m_analysisPanel) {
        m_analysisPanel->setVisible(analysisMode);
    }
    if (m_settingsPanel) {
        m_settingsPanel->setVisible(index == 4);
    }
    updateAiDock();
    positionParameterActionPanel();
}

void MainWindow::updateSettingsNavBadge(bool hasUpdate, const QString &latestVersion)
{
    if (m_modeButtons.size() <= 4 || !m_modeButtons.at(4)) {
        return;
    }
    QPushButton *settingsBtn = m_modeButtons.at(4);
    const QSize iconSize(24, 24);
    if (!hasUpdate) {
        settingsBtn->setIcon(UiIconUtils::icon(QStringLiteral(":/nav_setting.png"), iconSize, iconSize));
        settingsBtn->setToolTip(QStringLiteral("\u8bbe\u5b9a"));
        return;
    }

    QPixmap base = UiIconUtils::pixmap(QStringLiteral(":/nav_setting.png"),
                                       iconSize,
                                       iconSize,
                                       UiIconUtils::BoundsMode::Alpha,
                                       {},
                                       1.0,
                                       4.0);
    QPainter painter(&base);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(QStringLiteral("#ffffff")));
    painter.drawEllipse(QPointF(19.5, 4.5), 4.2, 4.2);
    painter.setBrush(QColor(QStringLiteral("#f06a14")));
    painter.drawEllipse(QPointF(19.5, 4.5), 3.0, 3.0);
    painter.end();

    QIcon badgedIcon;
    badgedIcon.addPixmap(base);
    settingsBtn->setIcon(badgedIcon);
    settingsBtn->setToolTip(
        latestVersion.isEmpty()
            ? QStringLiteral("\u8bbe\u5b9a \u00b7 \u6709\u66f4\u65b0")
            : QStringLiteral("\u65b0\u7248\u672c v%1").arg(latestVersion));
}
