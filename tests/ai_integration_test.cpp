#include "mainwindow.h"
#include "bodeplot.h"
#include "demodevice.h"
#include "pilltooltip.h"
#include "testport.h"
#include "modefields.h"
#include "aipolicy.h"
#include "mcpbridge.h"
#include <QApplication>
#include <QClipboard>
#include <QAbstractItemView>
#include <QHelpEvent>
#include <QMouseEvent>
#include <QScrollBar>
#include <QDialog>
#include <QDir>
#include <QJsonDocument>
#include <QJsonArray>
#include <QProcess>
#include <QPlainTextEdit>
#include <QPointer>
#include <QTextBrowser>
#include <QTextDocumentFragment>
#include <QButtonGroup>
#include <QStackedWidget>
#include <QScrollArea>
#include <QSerialPortInfo>
#include <QSettings>
#include <QTemporaryDir>
#include <QThread>
#include <QRegularExpression>
#include <cmath>

namespace
{
void requireAi(bool condition, const char *message)
{
    if (!condition)
        qFatal("AI test failed: %s", message);
}

void pump(int duration = 40)
{
    QEventLoop loop;
    QTimer::singleShot(duration, &loop, &QEventLoop::quit);
    loop.exec();
}

void capture(QWidget &w, QString name)
{
    const QString path = qEnvironmentVariable("VL_CAPTURE_DIR");
    if (!path.isEmpty()) {
        QDir().mkpath(path);
        requireAi(w.grab().save(path + "/" + name + ".png"), "snapshot");
    }
}

void verifyRoundedPopup(QComboBox *combo, const char *label)
{
    auto *popup = combo->view()->window();
    requireAi(combo->view()->verticalScrollBar()->maximum() == 0, label);
    requireAi(popup->testAttribute(Qt::WA_TranslucentBackground), label);
    requireAi((popup->windowFlags() & Qt::NoDropShadowWindowHint) != 0, label);
    requireAi((popup->windowFlags() & Qt::FramelessWindowHint) != 0, label);
    requireAi(popup->mask().isEmpty(), label);

    const QImage img = popup->grab().toImage().convertToFormat(QImage::Format_ARGB32);
    requireAi(!img.isNull() && img.width() > 40 && img.height() > 40, label);
    const int w = img.width();
    const int h = img.height();
    // All four outer corners must be fully transparent (no black spikes).
    requireAi(img.pixelColor(0, 0).alpha() == 0 && img.pixelColor(w - 1, 0).alpha() == 0
            && img.pixelColor(0, h - 1).alpha() == 0 && img.pixelColor(w - 1, h - 1).alpha() == 0,
        label);
    // Border must be visibly closed on all four edges (non-white, non-transparent stroke).
    auto hasBorderNear = [&](int x0, int y0, int dx, int dy) {
        for (int i = 0; i < 6; ++i) {
            const QColor c = img.pixelColor(qBound(0, x0 + dx * i, w - 1), qBound(0, y0 + dy * i, h - 1));
            if (c.alpha() > 160 && c.red() < 245 && c.green() < 245 && c.blue() < 245)
                return true;
        }
        return false;
    };
    requireAi(hasBorderNear(w / 2, 0, 0, 1) && hasBorderNear(w / 2, h - 1, 0, -1)
            && hasBorderNear(0, h / 2, 1, 0) && hasBorderNear(w - 1, h / 2, -1, 0),
        label);
    // All four rounded corner diagonals must also cross the closed border arc.
    auto hasCornerArc = [&](int x0, int y0, int dx, int dy) {
        for (int i = 1; i < 24; ++i) {
            const QColor c = img.pixelColor(qBound(0, x0 + dx * i, w - 1), qBound(0, y0 + dy * i, h - 1));
            if (c.alpha() > 120 && c.red() < 245 && c.green() < 245 && c.blue() < 245)
                return true;
        }
        return false;
    };
    requireAi(hasCornerArc(0, 0, 1, 1) && hasCornerArc(w - 1, 0, -1, 1)
            && hasCornerArc(0, h - 1, 1, -1) && hasCornerArc(w - 1, h - 1, -1, -1),
        label);
}

void verifyChoicePopup(QComboBox *combo, const QString &snapshot)
{
    requireAi(combo && combo->isVisible() && combo->count(), "visible choice");
    const int selected = combo->currentIndex();
    const auto value = combo->currentData();
    combo->showPopup();
    pump();
    auto *list = combo->view();
    requireAi(list->isVisible() && list->currentIndex().row() == selected, "highlight current choice");
    capture(*list->window(), snapshot);
    if (combo->count() <= 3 || list->verticalScrollBar()->maximum() == 0)
        verifyRoundedPopup(combo, "choice popup rounded surface");
    for (int i = 0; i < combo->count(); ++i) {
        const auto item = combo->model()->index(i, 0);
        const auto rect = list->visualRect(item);
        const int available = qMin(rect.width(), list->viewport()->width());
        requireAi(rect.height() >= 30 && available >= list->fontMetrics().horizontalAdvance(combo->itemText(i)) + 44,
            "choice labels and checkmark fit");
    }
    QKeyEvent cancel(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
    QApplication::sendEvent(list, &cancel);
    pump();
    requireAi(!list->isVisible() && combo->currentIndex() == selected && combo->currentData() == value,
        "cancel does not change the selected value");
}

void verifyPillToolTip(QWidget *target, const QString &expectedText, const QString &captureName = {})
{
    requireAi(target && target->isVisible(), "tooltip target visible");
    const QPoint localCenter = target->rect().center();
    const QPoint globalCenter = target->mapToGlobal(localCenter);
    QHelpEvent tipEvent(QEvent::ToolTip, localCenter, globalCenter);
    QApplication::sendEvent(target, &tipEvent);
    pump(20);
    requireAi(PillToolTip::isVisible() && PillToolTip::currentText() == expectedText, "pill tooltip text");
    auto *tip = PillToolTip::popupWidget();
    requireAi(tip && tip->testAttribute(Qt::WA_TranslucentBackground)
            && (tip->windowFlags() & Qt::NoDropShadowWindowHint) != 0,
        "pill tooltip translucent no-shadow");
    const QImage img = tip->grab().toImage().convertToFormat(QImage::Format_ARGB32);
    requireAi(!img.isNull() && img.width() > 20 && img.height() >= 24, "pill tooltip size");
    requireAi(img.pixelColor(0, 0).alpha() == 0 && img.pixelColor(img.width() - 1, 0).alpha() == 0
            && img.pixelColor(0, img.height() - 1).alpha() == 0
            && img.pixelColor(img.width() - 1, img.height() - 1).alpha() == 0,
        "pill tooltip transparent corners");
    bool hasDarkPill = false;
    bool hasWhiteText = false;
    for (int y = 0; y < img.height(); ++y) {
        for (int x = 0; x < img.width(); ++x) {
            const QColor c = img.pixelColor(x, y);
            if (c.alpha() > 220 && c.red() < 45 && c.green() < 45 && c.blue() < 45)
                hasDarkPill = true;
            if (c.alpha() > 220 && c.red() > 220 && c.green() > 220 && c.blue() > 220)
                hasWhiteText = true;
        }
    }
    requireAi(hasDarkPill && hasWhiteText, "pill tooltip black bg and white text");
    if (!captureName.isEmpty())
        capture(*tip, captureName);
    QEvent leave(QEvent::Leave);
    QApplication::sendEvent(target, &leave);
    pump(10);
    requireAi(!PillToolTip::isVisible(), "pill tooltip hides on leave");
}
}

class AiIntegrationTest
{
public:
    static void run()
    {
        qputenv("VECTOR_LINK_INITIAL_CHECK_DELAY_MS", "600000");
        if (!qEnvironmentVariableIsSet("VL_TEST_AGENT_PORT"))
            qputenv("VECTOR_LINK_PIPE", "VectorLinkTest-" + QByteArray::number(QCoreApplication::applicationPid()));
        QTemporaryDir dir;
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, dir.path());
        QCoreApplication::setOrganizationName("Vector Link Test");
        QCoreApplication::setApplicationName("AI UI");
        QSettings().setValue("ai/permissionLevel", 2);
        requireAi(AiPolicy::permissionLevel() == 1, "legacy suggestions must never enable runs");
        QSettings().remove("ai/permissionLevel");
        requireAi(AiPolicy::permissionLevel() == 0, "new profiles start at L0");
        MainWindow w;
        w.preloadDeferredPages();
        w.resize(1366, 768);
        w.selectNavigationMode(0);
        w.show();
        pump();
        requireAi(w.m_firmwareVerifyBadge && w.m_firmwareVerifyBadge->text() == QStringLiteral("校验通过")
                && w.m_firmwareBaseAddrValue && w.m_firmwareBaseAddrValue->text() == "0x08005000"
                && w.m_firmwareCrcValue && w.m_firmwareCrcValue->text().startsWith("0x"),
            "firmware page auto-loads and verifies built-in image");
        capture(w, "firmware-idle");
        w.onFirmwareProgressChanged(48, QStringLiteral("Uploading firmware"));
        pump();
        capture(w, "firmware-flashing");
        w.importLatestFirmware();
        pump();
        w.selectNavigationMode(1);
        pump();
        verifyChoicePopup(w.m_portCombo, "port");
        auto parameterPage = [&w](const QString &title) {
            for (auto *button : w.m_parameterPanel->findChildren<QPushButton *>("parameterMenuItem"))
                if (button->text().trimmed() == title)
                    button->click();
            pump();
        };
        parameterPage("Encoder");
        capture(w, "encoder-page");
        int checked = 0;
        for (auto *combo : w.m_parameterPanel->findChildren<QComboBox *>("paramEditCombo")) {
            if (!combo->isVisible())
                continue;
            const int id = combo->parentWidget()->property("gainParamId").toInt();
            if (id == 0x107 || id == 0x10c) {
                requireAi(combo->currentText() == "5.31 Mbps" && combo->currentData().toDouble() == 1.0
                    && combo->itemData(0).toDouble() == 0 && combo->itemData(2).toDouble() == 2, "SPI mapping");
            }
            verifyChoicePopup(combo, QString("encoder-%1").arg(id, 0, 16));
            ++checked;
        }
        requireAi(checked == 5, "both encoders and external type");
        parameterPage("CAN");
        auto *baud = w.m_parameterPanel->findChild<QStackedWidget *>("parameterEditor")->currentWidget()
                         ->findChild<QComboBox *>("paramEditCombo");
        requireAi(baud && baud->count() == 9 && baud->currentData().toDouble() == 1000, "CAN mapping");
        verifyChoicePopup(baud, "can-baudrate");
        parameterPage("Motor");
        w.selectNavigationMode(4);
        pump();
        auto *toggle = w.findChild<QAbstractButton *>("aiAccessToggle");
        requireAi(toggle && !toggle->isChecked() && !w.m_mcp && w.m_aiDock->isHidden(), "default off");
        toggle->click();
        pump(245);
        requireAi(w.m_mcp && !w.m_aiPanel && w.m_aiDock->isHidden(), "lazy drawer");
        capture(w, "settings");
        auto *settingsLevel = w.findChild<QComboBox *>("settingsPermission");
        requireAi(settingsLevel && settingsLevel->currentIndex() == 0, "settings starts read only");
        if (qEnvironmentVariableIsSet("VL_TEST_AGENT_PORT")) {
            checkAgentUsb(w);
            return;
        }
        for (auto *button : w.findChildren<QPushButton *>())
            if (button->accessibleName() == "打开 AI 使用指南")
                button->click();
        pump();
        auto *guide = w.findChild<QDialog *>("aiGuide");
        requireAi(guide && guide->isVisible(), "guide opens");
        auto *nav = guide->findChild<QButtonGroup *>();
        auto *pages = guide->findChild<QStackedWidget *>();
        auto *search = guide->findChild<QLineEdit *>();
        requireAi(nav && pages && pages->count() == 4 && search, "guide navigation and search");
        const QStringList contents { "离线安装技能", "参数和操作", "vl_manage_math_channel", "L2 直接控制" };
        for (int i = 0; i < pages->count(); ++i) {
            nav->button(i)->click();
            pump();
            auto *view = qobject_cast<QTextBrowser *>(pages->currentWidget());
            requireAi(view && pages->currentIndex() == i && view->toPlainText().contains(contents[i])
                    && !view->toPlainText().contains("description:") && view->horizontalScrollBar()->maximum() == 0,
                "guide content and wrapping");
            capture(*guide, QString("guide-%1").arg(i));
        }
        nav->button(1)->click();
        auto *skill = qobject_cast<QTextBrowser *>(pages->currentWidget());
        emit skill->anchorClicked(QUrl("TOOLS.md"));
        requireAi(pages->currentIndex() == 2, "guide internal link");
        search->setText("vl_start_stream");
        auto *tools = qobject_cast<QTextBrowser *>(pages->currentWidget());
        requireAi(tools->textCursor().selectedText() == "vl_start_stream", "find tool in page");
        search->clear();
        guide->resize(640, 420);
        pump();
        capture(*guide, "guide-small");
        requireAi(tools->horizontalScrollBar()->maximum() == 0, "guide fits narrow viewport");
        guide->close();
        pump();
        requireAi(!w.findChild<QComboBox *>("aiProvider"), "external only");
        auto *access = w.findChild<QAbstractButton *>("mcpEnabled");
        access->click();
        requireAi(w.m_aiEnabled && w.m_mcp->status() == "未启用", "local assistant without external clients");
        access->click();
        const auto oldOuter = qgetenv("VECTOR_LINK_LAUNCHER_EXE");
        const QString outer = dir.filePath("上位机 v2.exe");
        requireAi(QFile::copy(QCoreApplication::applicationFilePath(), outer), "mock outer exe");
        qputenv("VECTOR_LINK_LAUNCHER_EXE", outer.toLocal8Bit());
        const auto stable = QDir::toNativeSeparators(outer);
        const auto config = QJsonDocument::fromJson(McpServer::configuration().toUtf8()).object();
        requireAi(config["mcpServers"].toObject()["vector-link"].toObject()["command"] == stable,
            "JSON uses outer launcher");
        for (auto *button : w.findChildren<QPushButton *>())
            if (button->accessibleName() == "复制 AI 安装指令")
                button->click();
        requireAi(QApplication::clipboard()->text().contains(stable)
                && QApplication::clipboard()->text().contains("vl_get_ui_state"), "copy stable install prompt");
        qputenv("VECTOR_LINK_LAUNCHER_EXE", "missing.exe");
        requireAi(McpServer::executable() == QDir::toNativeSeparators(QCoreApplication::applicationFilePath()),
            "portable fallback");
        qputenv("VECTOR_LINK_LAUNCHER_EXE", oldOuter);
        requireAi(McpServer::exportKit(dir.filePath("kit.zip")), "offline kit export");
        settingsLevel->setCurrentIndex(1);
        settingsLevel->showPopup();
        pump();
        verifyRoundedPopup(settingsLevel, "settings permission popup clean rounded border");
        capture(*settingsLevel->view()->window(), "settings-permissions");
        settingsLevel->hidePopup();
        pump();
        w.m_versionMiddleSection->show();
        pump();
        capture(w, "settings-expanded");
        w.selectNavigationMode(2);
        pump();
        capture(w, "launcher");
        checkHover(w.m_aiIcon);
        w.m_aiIcon->click();
        pump(270);
        requireAi(w.m_aiPanel && w.m_aiPanel->isVisible(), "open drawer");
        auto *permission = w.m_panelPermission;
        requireAi(!w.findChild<QPlainTextEdit *>("assistantPrompt") && !w.findChild<QPushButton *>("sendPrompt")
                && permission && permission->count() == 3 && permission->currentIndex() == 1, "standalone permission");
        requireAi(!w.m_mcp->hasClient() && w.m_aiPanelStatus->parentWidget()->styleSheet().contains("#f3f3f3"), "idle gray");
        auto *disconnectAction = w.m_aiPanel->findChild<QPushButton *>("releaseAiClient");
        requireAi(!disconnectAction->isVisible() && !disconnectAction->isEnabled() && w.m_aiDisconnect->isHidden(), "no idle action");
        capture(w, "idle");
        permission->showPopup();
        const auto *popup = permission->view()->window();
        const auto initialPosition = popup->pos();
        pump();
        verifyRoundedPopup(permission, "sidebar permission popup clean rounded border");
        requireAi(popup->pos() == initialPosition, "permission popup stays in place");
        requireAi(permission->view()->window()->geometry().bottom() < permission->mapToGlobal(QPoint()).y(),
            "upward permissions");
        capture(*permission->view()->window(), "permissions");
        permission->hidePopup();
        // Optional isolated window for exercising external stdio clients without a device.
        if (qEnvironmentVariableIsSet("VL_TEST_STDIO_WINDOW")) {
            const auto stop = qEnvironmentVariable("VL_TEST_STDIO_WINDOW");
            QString last;
            for (int i = 0; i < 900 && !QFile::exists(stop); ++i) {
                const auto state = w.m_mcp->status() + w.m_lastAiResult;
                if (state != last) {
                    last = state;
                    const auto kind = w.m_mcp->hasClient() ? "live" : w.m_mcp->recentlyActive() ? "recent" : "idle";
                    qInfo() << kind << w.m_mcp->status();
                    capture(w, QString("stdio-") + kind);
                }
                pump(100);
            }
            return;
        }
        QProcess bridge;
        bridge.start(QCoreApplication::applicationDirPath() + "/Vector_Link.exe", { "--mcp" });
        requireAi(bridge.waitForStarted(), "launch MCP client bridge");
        QProcess *client = &bridge;
        int seq = 0;
        auto rpc = [&](QString method, QJsonObject params = QJsonObject {}) {
            auto msg = QJsonObject { { "jsonrpc", "2.0" }, { "method", method }, { "params", params },
                { "id", ++seq } };
            client->write(QJsonDocument(msg).toJson(QJsonDocument::Compact) + "\n");
            for (int i = 0; i < 500 && !client->canReadLine(); ++i)
                pump(10);
            const auto response = QJsonDocument::fromJson(client->readLine()).object();
            requireAi(response.value("id").toInt() == seq, "stdio response id");
            return response;
        };
        auto call = [&](QString name, QJsonObject args = QJsonObject {}) {
            return rpc("tools/call", { { "name", name }, { "arguments", args } });
        };
        const QJsonObject info { { "clientInfo", QJsonObject { { "name", "Test Agent" } } } };
        requireAi(rpc("initialize", info).contains("result"), "initialize");
        requireAi(rpc("resources/list")["result"].toObject()["resources"].toArray().size() == 4, "AI guides");
        requireAi(rpc("resources/read", { { "uri", "vector-link://guide/SKILL.md" } })["result"]
            .toObject()["contents"].toArray().first().toObject()["text"].toString().contains("vl_get_status"),
            "embedded skill");
        requireAi(rpc("resources/read", { { "uri", "file:///arbitrary" } }).contains("error"), "guide whitelist");
        requireAi(rpc("tools/list")["result"].toObject()["tools"].toArray().size() == 24, "24 MCP tools");
        auto ok = [&](QString name, QJsonObject args = QJsonObject {}) {
            const auto result = call(name, args).value("result").toObject();
            requireAi(result.value("isError") == false, qPrintable(name));
            return QJsonDocument::fromJson(
                result.value("content").toArray().first().toObject()["text"].toString().toUtf8())
                .object();
        };
        requireAi(!w.m_mcp->hasClient(), "discovery never claims control");
        requireAi(ok("vl_get_ui_state")["page"] == "debug", "GUI state");
        requireAi(w.m_mcp->hasClient() && w.m_aiPanelStatus->parentWidget()->styleSheet().contains("#e2f6e9")
            && w.m_aiPanelStatus->text().contains("Test Agent") && w.m_aiPanelStatus->text().contains("未上报"),
            "green on connect and unknown model");
        ok("vl_report_diagnosis", { { "summary", "测试反馈" }, { "model", "Mock Model" } });
        requireAi(w.m_aiPanelStatus->text().contains("Mock Model") && w.m_aiResult->text().contains("测试反馈"),
            "external result and model");
        ok("vl_get_status");
        requireAi(w.m_aiResult->text().contains("测试反馈") && !w.m_aiHistory->toPlainText().contains("测试反馈"),
            "polling preserves result and diagnosis is not duplicated in the action log");
        QProcess second;
        second.start(QCoreApplication::applicationDirPath() + "/Vector_Link.exe", { "--mcp" });
        requireAi(second.waitForStarted(), "second client");
        client = &second;
        rpc("initialize", { { "clientInfo", QJsonObject { { "name", "Other Agent" } } } });
        auto rejected = call("vl_navigate", { { "page", "settings" } });
        requireAi(rejected["result"].toObject()["isError"].toBool()
                && QJsonDocument(rejected).toJson().contains("CLIENT_BUSY")
                && w.m_currentModeIndex == 2 && w.m_mcp->clientName() == "Test Agent"
                && w.m_aiResult->text().contains("测试反馈"), "non-owner may not act or change results");
        requireAi(QJsonDocument(call("vl_get_status")).toJson().contains("CLIENT_BUSY"), "busy even for reads");
        requireAi(disconnectAction->isVisible() && disconnectAction->isEnabled() && !w.m_aiDisconnect->isHidden(), "live action");
        disconnectAction->click();
        pump();
        requireAi(!w.m_mcp->hasClient() && w.m_aiPanelStatus->parentWidget()->styleSheet().contains("#f3f3f3"), "manual release");
        requireAi(ok("vl_get_ui_state")["agent"] == "Other Agent" && !w.m_aiPanelStatus->text().contains("Mock Model"),
            "second client takes ownership without stale model");
        ok("vl_get_status");
        const auto meta = w.m_aiResultMeta->toolTip().isEmpty()
            ? w.m_aiResultMeta->text() : w.m_aiResultMeta->toolTip();
        requireAi(meta.endsWith("Other Agent"), "handoff identifies new agent");
        requireAi(!w.m_aiResult->text().contains("测试反馈"), "handoff replaces previous result");
        requireAi(w.m_aiDiagnostics->toPlainText().contains("测试反馈"), "handoff retains diagnosis");
        second.closeWriteChannel();
        requireAi(second.waitForFinished(3000), "second EOF");
        pump();
        requireAi(!w.m_mcp->hasClient() && w.m_mcp->recentlyActive() && disconnectAction->isHidden()
            && !disconnectAction->isEnabled() && w.m_aiDisconnect->isHidden()
            && w.m_aiPanelStatus->text().contains("最近访问") && w.m_aiPanelStatus->text().contains("已断开")
            && w.m_aiPanelStatus->parentWidget()->styleSheet().contains("#e2f6e9"), "short client leaves a receipt only");
        capture(w, "recent");
        client = &bridge;
        ok("vl_get_ui_state");
        requireAi(!w.m_mcp->recentlyActive() && w.m_aiPanelStatus->text().contains("Test Agent"),
            "a new owner replaces the receipt immediately");
        const auto threadProbe = [&](QString id) {
            return rpc("tools/call", { { "name", "vl_get_status" },
                { "_meta", QJsonObject { { "sessionId", id } } } });
        };
        requireAi(!threadProbe("session1")["result"].toObject()["isError"].toBool(true), "bind session");
        requireAi(QJsonDocument(threadProbe("session2")).toJson().contains("CLIENT_BUSY"), "reject other sessions");
        requireAi(!threadProbe("session1")["result"].toObject()["isError"].toBool(true), "owner retained");
        requireAi(QJsonDocument(threadProbe("session2")).toJson().contains("CLIENT_BUSY"), "no implicit takeover");
        access->click();
        pump();
        access->click();
        pump();
        requireAi(ok("vl_get_ui_state")["page"] == "debug", "first probe reconnects after GUI restart");
        for (const auto &name : ModeFields::modes()) {
            const auto fields = ok("vl_get_mode_fields", { { "mode", name } }).value("fields").toArray();
            requireAi(fields.size() == ModeFields::ids(ModeFields::modes().indexOf(name)).size(),
                "mode field discovery");
        }
        requireAi(call("vl_set_mode_parameter",
                      { { "mode", "position" }, { "field", "Pos Ref" }, { "value", 1.0 } })["result"]
                      .toObject()["content"]
                      .toArray()
                      .first()
                      .toObject()["text"]
                      .toString()
                      .contains("L2"),
            "L1 blocks mode assignment");
        auto runArgs = QJsonObject { { "mode", "motor_identification" } };
        requireAi(call("vl_request_run", runArgs)["result"]
                      .toObject()["content"]
                      .toArray()
                      .first()
                      .toObject()["text"]
                      .toString()
                      .contains("L2"),
            "L1 blocks runs");
        permission->setCurrentIndex(2);
        requireAi(settingsLevel->currentIndex() == 2, "permission sync");
        pump();
        auto *notice = w.findChild<QDialog *>("aiRunNotice");
        requireAi(notice && notice->isVisible() && !notice->isModal(), "L2 risk notice");
        capture(*notice, "run-notice");
        notice->close();
        requireAi(AiPolicy::permissionLevel() == 2, "notice is informational");
        requireAi(AiPolicy::permits("vl_propose_parameters"), "L2 includes L1");
        requireAi(
            call("vl_request_run", runArgs)["result"].toObject()["isError"] == true, "must be connected");
        requireAi(
            call("vl_request_run", { { "mode", "unknown" } }).contains("error"), "invalid mode rejected");
        permission->showPopup();
        pump();
        capture(*permission->view()->window(), "permissions-l2");
        permission->hidePopup();
        pump();
        requireAi(permission->width() >= permission->fontMetrics().horizontalAdvance(permission->currentText()) + 16
                && permission->styleSheet().contains("border:none")
                && permission->styleSheet().contains("down-arrow{image:none"),
            "full L2 text in borderless arrowless control");
        verifyPillToolTip(permission, QStringLiteral("更改权限"), QStringLiteral("tooltip-permission"));
        verifyPillToolTip(w.m_clearAiLog, QStringLiteral("清除操作记录"), QStringLiteral("tooltip-clear-log"));
        verifyPillToolTip(w.m_modeButtons.at(3), QStringLiteral("分析"), QStringLiteral("tooltip-analysis"));
        ok("vl_report_diagnosis", { { "summary", "已打开调试页并读取各模式字段。" },
            { "model", "Mock Model" }, { "evidence", "测试设备未连接，没有执行参数写入。" } });
        pump();
        checkHover(permission);
        requireAi(permission->currentText().contains("直接控制") && permission->itemText(0).contains("只读访问")
            && permission->itemText(1).contains("辅助操作"), "permission labels");
        requireAi(w.m_clearAiLog->text().isEmpty()
            && w.m_clearAiLog->icon().cacheKey() == w.m_topClearFaultButton->icon().cacheKey()
            && w.m_clearAiLog->x() > permission->x() && qAbs(w.m_clearAiLog->y() - permission->y()) < 8,
            "operation broom lives next to permissions");
        const auto icon = disconnectAction->grab().toImage();
        pump(150);
        requireAi(icon == disconnectAction->grab().toImage()
            && icon.pixelColor(icon.rect().center()) == QColor(Qt::white), "static disconnect icon");
        capture(*w.m_aiPanel, "sidebar");
        capture(w, "level2");
        auto *history = w.m_aiPanel->findChild<QScrollArea *>("aiScroll");
        history->verticalScrollBar()->setValue(history->verticalScrollBar()->maximum());
        pump();
        capture(w, "scrolled");
        const auto diagnoses = w.m_diagnostics;
        requireAi(w.m_clearAiLog->isEnabled() && !w.m_aiLog.isEmpty(), "clear available");
        w.m_clearAiLog->click();
        requireAi(w.m_aiLog.isEmpty() && w.m_diagnostics == diagnoses && !w.m_clearAiLog->isEnabled()
            && w.m_mcp->hasClient() && w.m_aiHistory->toPlainText().contains("暂无操作"), "clear operations only");
        permission->setCurrentIndex(0);
        requireAi(QSettings().value("ai/permissionLevelV2", -1).toInt() == 0, "remember L0");
        ok("vl_get_status");
        requireAi(call("vl_start_stream")
                      .value("result")
                      .toObject()["content"]
                      .toArray()
                      .first()
                      .toObject()["text"]
                      .toString()
                      .contains("L1"),
            "L0 cannot collect");
        requireAi(w.m_aiResult->text().contains("L1"), "permission failure shown in sidebar");
        requireAi(call("vl_propose_parameters",
                      { { "id", 298 }, { "before", 0.5 }, { "value", 0.76 }, { "reason", "test" } })
                      .value("result")
                      .toObject()["content"]
                      .toArray()
                      .first()
                      .toObject()["text"]
                      .toString()
                      .contains("L1"),
            "L0 no proposals");
        permission->setCurrentIndex(1);
        requireAi(QSettings().value("ai/permissionLevelV2", -1).toInt() == 1, "remember L1");
        requireAi(AiPolicy::permits("vl_propose_parameters") && AiPolicy::permits("vl_configure_channels"),
            "L1 allows both suggestions and channel configuration");
        ok("vl_navigate", { { "page", "analysis" }, { "tab", "speed" } });
        requireAi(w.m_analysisPages->currentIndex() == 1, "analysis page");
        for (int page : {0, 1}) {
            w.m_analysisPages->setCurrentIndex(page);
            w.m_sweepMode = page;
            w.m_bodePlot->setPlan(10, 80);
            w.m_bodePlot->beginSweep();
            w.m_bodePlot->setOpenLoopMode(page == 0);
            // T = 1 at -60 degrees gives |T/(1-T)| = 1, one octave before -3 dB.
            w.m_bodePlot->addPoint(10, 0, -30);
            w.m_bodePlot->addPoint(20, 0, -60);
            w.m_bodePlot->addPoint(40, -3, -90);
            w.m_bodePlot->addPoint(80, -8, -110);
            w.onSweepFinished({});
            const auto &result = w.m_analysisResults[page];
            requireAi(result.fc->text() == "20.00" && result.bandwidth->text() == "40.00"
                    && result.pm->text() == "60.0" && result.bandwidth->isReadOnly(),
                "open-loop crossover and closed-loop bandwidth must be distinct");
            pump();
            capture(*w.m_analysisPages, page ? "speed-results" : "current-results");
        }
        w.m_bodePlot->clearData();
        ok("vl_set_debug_tab", { { "tab", "speed" } });
        ok("vl_focus_parameter", { { "id", 0x12a } });
        ok("vl_set_viewport", { { "span_s", 2 } });
        ok("vl_configure_channels", { { "action", "add" }, { "channels", QJsonArray { "vbus" } } });
        requireAi(w.m_selection.ids.contains(0x2c), "vbus added");
        ok("vl_configure_channels", { { "action", "remove" }, { "channels", QJsonArray { "vbus" } } });
        requireAi(!w.m_selection.ids.contains(0x2c), "vbus removed");
        const auto created = ok("vl_manage_math_channel",
            { { "action", "create" }, { "name", "Sum" }, { "axis", "current" }, { "expression", "ia+ib" } });
        const auto key = created.value("key").toString();
        ok("vl_set_channel_style", { { "key", key }, { "color", "#123456" } });
        ok("vl_manage_math_channel", { { "key", key }, { "action", "hide" } });
        ok("vl_manage_math_channel", { { "key", key }, { "action", "show" } });
        ok("vl_manage_math_channel", { { "key", key }, { "action", "delete" } });
        requireAi(w.m_math.isEmpty(), "math lifecycle");
        requireAi(call("vl_start_stream").value("result").toObject().value("isError").toBool(),
            "disconnected start");
        requireAi(call("vl_get_telemetry", { { "channels", QJsonArray { "vbus" } } })
                      .value("result")
                      .toObject()
                      .value("isError")
                      .toBool(),
            "no stale voltage");
        requireAi(call("vl_write")["error"].isObject(), "unauthorized tool");
        requireAi(call("vl_get_status", { { "id", 1 } })["error"].isObject(), "unexpected fields");
        requireAi(!call("vl_get_status")["result"].toObject()["isError"].toBool(true), "socket status");
        requireAi(call("vl_propose_parameters",
                      { { "id", 0 }, { "value", 2 }, { "before", 0 }, { "reason", "test" } })["result"]
                      .toObject()["isError"]
                      .toBool(),
            "mode cannot be proposed");
        requireAi(
            call("vl_report_diagnosis",
                { { "summary", QStringLiteral("模拟诊断 · 速度环阶跃响应") },
                    { "evidence",
                        QStringLiteral(
                            "给定变化后出现超调。建议核对速度环比例增益，并在相同工况下复测。") } })["result"]
                        .toObject()["isError"]
                    == false
                && !w.m_diagnostics.isEmpty(),
            "diagnosis");
        w.syncParameterUiValueByKey("speed kp", 0.5);
        w.m_proposals.insert(0x12a, { 0x12a, 0.5f, 0.76, QStringLiteral("模拟建议，仅用于界面测试。"), 0 });
        w.refreshAiProposals();
        w.locateGain(0x12a);
        pump();
        int visible = 0;
        for (auto *btn : w.findChildren<QAbstractButton *>("acceptGainArrow"))
            visible += btn->isVisible();
        requireAi(visible == 1, "locate arrow");
        double old = 0;
        requireAi(w.readParameterUiValueByKey("speed kp", &old) && old == 0.5, "suggestion mutated editor");
        for (auto size : { QSize(760, 440), QSize(960, 720), QSize(1366, 768), QSize(1920, 1080) }) {
            w.resize(size);
            for (int index : { 1, 2, 3 }) {
                w.selectNavigationMode(index);
                pump();
                requireAi(w.size() == size && w.m_topReserve->height() == 38
                        && w.m_topReserve->width() == size.width(),
                    "top bar or minimum size changed");
                requireAi(w.m_aiDock->width() == 320 && w.m_aiDock->isVisible(), "drawer size");
                requireAi(w.m_paramActionPanel->geometry().right() == w.centralWidget()->width() - 13,
                    "top right moved");
                if (index == 2)
                    capture(w, QString("debug-%1").arg(size.width()));
                if (size.width() == 960 && index != 2)
                    capture(w, QString("mode-%1").arg(index));
            }
        }
        w.resize(1366, 768);
        w.selectNavigationMode(2);
        auto *plot = w.m_axes[0].plot;
        PlotSeriesBatch original;
        original.keys = { 0.0 };
        original.values = { 0.25 };
        plot->appendSamples({ { "ia", original } });
        buildTestFormula(w);
        requireAi(plot->channelSnapshot("ia", 0).size() == 1, "adding a formula erased history");
        requireAi(w.m_waveChannelLimitSpin->value() == 7, "raise source budget");
        w.m_axes[0].selector->click();
        pump();
        auto *menu = w.m_axes[0].menu;
        requireAi(menu && menu->actions().last()->text() == "User defined", "formula menu");
        auto *fixed = menu->actions().first()->menu();
        auto *derived = menu->actions().at(menu->actions().size() - 2)->menu();
        requireAi(fixed && fixed->actions().size() == 2 && fixed->actions().at(0)->text() == "Show"
                && fixed->actions().at(1)->text() == "Edit",
            "physical menu has only Show/Edit");
        requireAi(derived && derived->actions().size() == 3 && derived->actions().at(2)->text() == "Delete",
            "math menu has Delete");
        menu->setActiveAction(derived->menuAction());
        pump(280);
        capture(*menu, "channel-menu");
        if (!derived->isVisible())
            derived->popup(menu->mapToGlobal(QPoint(menu->width(), 0)));
        pump();
        capture(*derived, "math-menu");
        derived->hide();
        menu->close();
        const auto selection = w.m_selection.ids;
        QTimer::singleShot(40, &w, [&w] {
            auto *dlg = w.findChild<QDialog *>("mathEditor");
            requireAi(dlg && dlg->isVisible(), "fixed channel editor");
            dlg->findChild<QLineEdit *>("channelName")->setText("Phase A");
            chooseColor(*dlg, "#3466ea");
            capture(*dlg, "fixed-editor");
            dlg->findChild<QPushButton *>("commitFormula")->click();
        });
        fixed->actions().at(1)->trigger();
        requireAi(w.m_axes[0].channels.first().label == "Phase A" && w.m_axes[0].channels.first().name == "ia"
                && w.m_axes[0].channels.first().color == QColor("#3466ea") && w.m_selection.ids == selection
                && plot->channelSnapshot("ia", 0).size() == 1,
            "fixed appearance must preserve key, subscription and history");
        plot->appendSamples({ { w.m_math.first().key, original } });
        QTimer::singleShot(40, &w, [&w] {
            auto *dlg = w.findChild<QDialog *>("mathEditor");
            chooseColor(*dlg, "#8451c7");
            dlg->findChild<QPushButton *>("commitFormula")->click();
        });
        derived->actions().at(1)->trigger();
        requireAi(plot->channelSnapshot(w.m_math.first().key, 0).size() == 1
                && w.m_axes[0].channels.last().color == QColor("#8451c7"),
            "recolor retains formula samples");
        fixed->actions().first()->trigger();
        requireAi(!plot->enabledChannels().contains("ia"), "hide fixed");
        fixed->actions().first()->trigger();
        requireAi(plot->enabledChannels().contains("ia"), "show fixed");
        w.clearWaveData();
        if (qEnvironmentVariableIsSet("VL_TEST_USB_PORT"))
            checkUsb(w, call);
        w.m_axes[0].selector->click();
        pump();
        const auto eye = menu->actionGeometry(menu->actions().first()).center();
        const QPoint point(20, eye.y());
        QMouseEvent release(QEvent::MouseButtonRelease, QPointF(point), QPointF(menu->mapToGlobal(point)),
            Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(menu, &release);
        requireAi(!plot->enabledChannels().contains("ia"), "eye shortcut");
        w.m_axes[0].actions.first()->trigger();
        auto *close = w.m_aiPanel->findChild<QPushButton *>("aiCollapse");
        requireAi(close && close->text().isEmpty(), "gray collapse icon");
        checkHover(close);
        checkHover(w.m_aiPanel->findChild<QPushButton *>("aiHeaderLogo"));
        close->click();
        pump(260);
        requireAi(!w.m_aiExpanded && w.m_aiIcon->isVisible(), "close drawer");
        auto &wave = w.m_device.waveform();
        requireAi(w.m_math.size() == 1 && w.m_selection.active.size() == 1, "create formula");
        requireAi(w.m_selection.ids.contains(0x38) && w.m_selection.ids.contains(0x36), "hidden sources");
        requireAi(!wave.running(), "formula must not auto-start");
        w.selectNavigationMode(4);
        toggle->click();
        pump();
        requireAi(w.m_proposals.isEmpty() && w.m_aiDock->isHidden(), "disable");
        requireAi(call("vl_get_status")["result"].toObject()["isError"].toBool(), "server disabled");
        if (qEnvironmentVariable("QT_SCALE_FACTOR") == "1.0" && !qEnvironmentVariableIsSet("VL_TEST_USB_PORT"))
            checkWaveformPolling(ok);
        bridge.closeWriteChannel();
        requireAi(bridge.waitForFinished(3000), "stdio EOF");
        if (qEnvironmentVariable("QT_SCALE_FACTOR") == "1.0")
            testModes();
        QSettings().setValue("ai/enabled", true);
        QSettings().setValue("ai/permissionLevelV2", 2);
        MainWindow restored;
        restored.preloadDeferredPages();
        restored.show();
        restored.selectNavigationMode(2);
        pump();
        requireAi(!restored.findChild<QDialog *>("aiRunNotice"), "silent L2 startup");
        restored.setAiEnabled(false);
        restored.setAiEnabled(true);
        pump();
        requireAi(!restored.findChild<QDialog *>("aiRunNotice"), "silent L2 re-enable");
        restored.m_aiIcon->click();
        pump(260);
        restored.m_device.resetTransport();
        auto *restoredLevel = restored.m_panelPermission;
        requireAi(restoredLevel->currentIndex() == 2 && AiPolicy::permissionLevel() == 2
                && !restored.findChild<QDialog *>("aiRunNotice"),
            "keep restored L2 across connection changes");
        capture(*restored.m_aiPanel, "restored-panel");
        for (int lower : {0, 1}) {
            restoredLevel->setCurrentIndex(lower);
            restoredLevel->setCurrentIndex(2);
            auto *reminder = restored.findChild<QDialog *>("aiRunNotice");
            requireAi(reminder && reminder->isVisible(), "warn on each transition to L2");
            reminder->close();
        }
        requireAi(restored.m_math.size() == 1 && restored.m_math.first().name == w.m_math.first().name
                && !restored.m_device.waveform().running(),
            "formula restore");
        requireAi(restored.m_math.first().color == "#8451c7"
                && restored.m_axes[0].channels.first().color == QColor("#3466ea")
                && restored.m_axes[0].channels.first().label == "Phase A",
            "restore saved curve colors");
    }

private:
    template <class Call> static void checkWaveformPolling(Call &ok)
    {
        DemoDevice transport;
        MainWindow sim(nullptr, &transport);
        sim.preloadDeferredPages();
        sim.startDemo();
        sim.setAiEnabled(true);
        sim.resize(1274, 1200);
        sim.show();
        ok("vl_report_diagnosis", { { "summary", "<b>plain text</b>" }, { "evidence", "one\ntwo" } });
        sim.m_aiIcon->click();
        pump(300);
        requireAi(sim.m_device.waveform().running() && !sim.m_serial->isOpen(), "isolated polling");
        const auto diagnosis = sim.m_aiDiagnostics->toPlainText();
        requireAi(diagnosis.endsWith("<b>plain text</b>\none\ntwo"), "plain multiline diagnosis");
        QPointer<QWidget> proposal = sim.m_aiList->itemAt(0)->widget();
        const double start = sim.m_device.waveform().lastTime();
        for (int i = 0; i < 85; ++i) {
            const auto reply = ok("vl_query_waveform",
                { { "channels", QJsonArray { "speed external", "pos m external" } }, { "max_points", 2 } });
            requireAi(reply["series"].toObject().size() == 2 && reply["streaming"].toBool()
                && reply["dropped_samples"].toInt() == 0, "polling preserves both live channels");
        }
        pump();
        requireAi(sim.m_device.waveform().lastTime() > start && sim.m_aiList->itemAt(0)->widget() == proposal
            && sim.m_aiDiagnostics->toPlainText() == diagnosis, "polling leaves unrelated sections intact");
        requireAi(sim.m_aiLog.isEmpty() && sim.m_aiResult->text().contains("均值")
            && !sim.m_clearAiLog->isEnabled(), "wave reads only refresh the latest feedback");
        const auto summary = sim.m_lastAiResult;
        ok("vl_get_channels");
        ok("vl_get_parameters");
        requireAi(sim.m_lastAiResult == summary && sim.m_aiLog.isEmpty(), "discovery is silent");
        capture(sim, "waveform-polling");
        for (int i = 0; i < 85; ++i)
            sim.recordAiResult("vl_set_mode_parameter", {}, { { "field", "Speed Kp" }, { "value", i } });
        pump();
        requireAi(sim.m_aiLog.size() == 80 && sim.m_aiHistory->toPlainText() == sim.m_aiLog.join('\n')
            && sim.m_aiHistory->verticalScrollBar()->maximum() == 0, "bounded selectable history");
        sim.m_aiHistory->selectAll();
        requireAi(sim.m_aiHistory->textCursor().selection().toPlainText() == sim.m_aiLog.join('\n'),
            "copy across history entries");
        sim.setAiEnabled(false);
    }

    static void testModes()
    {
        TestPort port;
        MainWindow sim(nullptr, &port);
        sim.preloadDeferredPages();
        sim.show();
        sim.selectNavigationMode(2);
        sim.updateSerialState(true);
        sim.setAiEnabled(true);
        sim.m_aiIcon->click();
        pump(260);
        sim.m_panelPermission->setCurrentIndex(2);
        float bus = 24, fault = 0;
        int modeWrites = 0, sweeps = 0;
        int rejection = 0;
        QHash<int, float> memory { { 0x11b, 10 }, { 0x11c, 250 }, { 0x101, 100 }, { 0x102, 50 },
            { 0x103, 60 } };
        int currentWrites = 0;
        float ref = 0, output = 5, phase = 10, modeRead = 0;
        bool mismatch = false;
        port.respond = [&](const QByteArray &frame) {
            const auto seq = quint8(frame[4]);
            const auto op = quint8(frame[6]);
            if (op == OpStreamStart) {
                port.receive(reply(FrameTypeStreamConfig, OpStreamConfigResp, seq,
                    QByteArray::fromHex("0101e803020000002c00")));
                QTimer::singleShot(15, &port, [&] {
                    auto payload = QByteArray::fromHex("00000000000001010000c841");
                    payload += buildWriteParamFrame(0, bus, 0).mid(10, 4);
                    port.receive(buildFrame(FrameTypeStreamData, OpStreamData, payload, false, 1));
                });
            } else if (op == OpParamReadOne || op == OpParamWriteOne) {
                int id = quint8(frame[8]) | (quint16(quint8(frame[9])) << 8);
                if (op == OpParamReadOne)
                    port.receive(param(OpParamReadOneResp, seq, id,
                        id == 0x135               ? ref
                            : id == 0x117         ? output
                            : id == 0x118         ? phase
                            : id == 0             ? modeRead
                            : memory.contains(id) ? memory.value(id)
                            : id == 0x119         ? 13
                            : id == 0x11a         ? 45
                            : id == 0x4c          ? fault
                                                  : 0));
                else {
                    if (id == 0)
                        ++modeWrites;
                    if (id == 0x135) {
                        ++currentWrites;
                        float v = 0;
                        std::memcpy(&v, frame.constData() + 10, sizeof(float));
                        if (!mismatch)
                            ref = v;
                    }
                    if (id == 0x117)
                        std::memcpy(&output, frame.constData() + 10, sizeof(float));
                    if (id != 0x135 && id != 0) {
                        float v;
                        std::memcpy(&v, frame.constData() + 10, sizeof(float));
                        memory[id] = v;
                    }
                    port.receive(reply(FrameTypeParam, OpParamWriteOneResp, seq, frame.mid(8, 6)));
                }
            } else if (op == OpSweepStart) {
                ++sweeps;
                auto payload = QByteArray::fromHex("010001001e000000803f");
                payload[1] = frame.at(8);
                if (rejection) {
                    payload[0] = payload[2] = 0;
                    payload[3] = char(rejection);
                }
                const auto response = reply(FrameTypeSweep, OpSweepConfigResp, seq, payload, rejection ? 6 : 0);
                QTimer::singleShot(5, &port, [&, response] { port.receive(response); });
            }
        };
        auto run = [&](QString mode) {
            auto result = sim.callAiTool("vl_request_run", { { "mode", mode } });
            qInfo() << mode << result;
            pump(40);
            return result.value("start_requested").toBool();
        };
        auto *level = sim.m_panelPermission;
        level->setCurrentIndex(1);
        requireAi(
            sim.callAiTool("vl_request_run", { { "mode", "current" } }).contains("error") && !modeWrites,
            "L1 must reject");
        level->setCurrentIndex(2);
        auto assign = [&](double amps) { return sim.callAiTool("vl_set_current_ref", { { "amps", amps } }); };
        level->setCurrentIndex(1);
        requireAi(assign(3).contains("error") && !currentWrites, "L1 current blocked");
        level->setCurrentIndex(2);
        output = 2;
        requireAi(assign(3).contains("error") && !currentWrites, "device current limit");
        output = 5;
        fault = 1;
        requireAi(assign(3).contains("error") && !currentWrites, "fault current blocked");
        fault = 0;
        requireAi(assign(2.345).contains("error") && !currentWrites, "invalid precision");
        requireAi(assign(3).value("verified").toBool(), "MCP current assignment");
        double ui = 0;
        requireAi(currentWrites == 1 && ref == 3 && !modeWrites
                && sim.readParameterUiValueByKey("current ref", &ui) && ui == 3,
            "current setpoint roundtrip");
        pump();
        capture(sim, "current-applied");
        modeRead = 1;
        sim.m_device.applyDeviceStatus(1, 0);
        requireAi(assign(-1.25).value("verified").toBool() && ref == -1.25f, "running current adjustment");
        mismatch = true;
        requireAi(assign(1).contains("error") && ref == -1.25f && currentWrites == 3, "readback mismatch");
        mismatch = false;
        modeRead = 2;
        sim.m_device.applyDeviceStatus(2, 0);
        requireAi(assign(3).contains("error") && currentWrites == 3, "speed mode rejects current");
        modeRead = 0;
        sim.m_device.applyDeviceStatus(0, 0);
        auto change = [&](QString mode, QString field, double value) {
            return sim.callAiTool(
                "vl_set_mode_parameter", { { "mode", mode }, { "field", field }, { "value", value } });
        };
        requireAi(change("speed", "Current Ref", 1).contains("error"), "wrong mode field");
        requireAi(
            change("motor_identification", "Phase Resistance", 2).contains("error"), "measurement write");
        requireAi(change("speed", "Speed Ref", 11).contains("error"), "speed limit");
        requireAi(change("sweep_iq", "Iq Ref sin", 8).contains("error"), "sweep limit");

        for (int page = 0; page < ModeFields::modes().size(); ++page) {
            const auto mode = ModeFields::modes().at(page);
            for (const auto id : ModeFields::ids(page)) {
                const auto &catalog = VectorLinkParameters::all();
                auto d = std::find_if(
                    catalog.cbegin(), catalog.cend(), [&](const auto &item) { return item.id == id; });
                requireAi(d != catalog.cend(), "missing field");
                const QString name = QString::fromUtf8(d->name);
                double value = QString::fromUtf8(d->defaultValue).toDouble();
                if (ModeFields::binary(id))
                    value = id == 0x12c ? 1 : 0;
                if (id == 0x135)
                    value = 1;
                if (id == 0x129)
                    value = 2.25;
                if (id == 0x12f)
                    value = -0.125;
                if (id == 0x130)
                    value = 0.25;
                if (id == 0x128)
                    value = 200;
                if (id >= 0x124 && id <= 0x127)
                    value = 0.1;
                if (id == 0x110)
                    value = 2;
                if (id == 0x113)
                    value = 0.2;
                if (id == 0x154 || id == 0x147)
                    value = 0.5;
                if (id == 0x144)
                    value = 1;
                if (id == 0x14e)
                    value = 150;
                if (id == 0x11b)
                    value = 10;
                auto result = change(mode, name, value);
                double displayed = 0;
                bool found = sim.readParameterUiValueByKey(ModeFields::syncKey(*d), &displayed);
                qInfo() << result << mode << name << found << displayed;
                requireAi(result.value("verified").toBool() && !modeWrites && !sweeps, "mode assign");
                requireAi(found && std::abs(displayed - value) < 1e-4, "mode editor sync");
            }
        }
        for (int mode : { 2, 3 }) {
            modeRead = mode;
            sim.m_device.applyDeviceStatus(mode, 0);
            auto result = change(mode == 2 ? "speed" : "position", mode == 2 ? "Speed Ref" : "Pos Ref", 0.5);
            requireAi(result.value("verified").toBool(), "running ref");
            modeRead = 0;
            sim.m_device.applyDeviceStatus(0, 0);
        }
        QTimer::singleShot(30, &sim, [level] { level->setCurrentIndex(1); });
        requireAi(!run("current") && !modeWrites, "downgrade during preflight blocks start");
        level->setCurrentIndex(2);
        bus = 4;
        requireAi(!run("motor_identification") && !modeWrites, "undervoltage");
        bus = 24;
        fault = 2;
        requireAi(!run("sweep_id") && !modeWrites && !sweeps, "fault prevents sweep");
        fault = 0;
        const QStringList modes = { "current", "speed", "position", "motor_identification",
            "encoder_calibration", "anticogging_calibration", "sweep_id", "sweep_iq", "sweep_speed" };
        for (int i = 0; i < modes.size(); ++i) {
            requireAi(run(modes[i]), "direct L2 start failed");
            requireAi(sim.m_device.mode() == (i < 6 ? i + 1 : i == 8 ? 2 : 1), "wrong mode");
            if (i >= 6)
                requireAi(sim.m_sweepRunning && sweeps == i - 5, "sweep did not start");
            auto stopped = sim.callAiTool("vl_stop_run", { { "target", i < 6 ? "motor" : "sweep" } });
            requireAi(!stopped.contains("error"), "stop failed");
            pump(75);
            requireAi(!sim.m_sweepRunning && sim.m_device.mode() == 0, "not stopped");
        }
        rejection = 10;
        const auto denied = sim.callAiTool("vl_request_run", { { "mode", "sweep_iq" } });
        pump(75);
        requireAi(denied["error"].toString().contains("Iq Ref sin")
                && denied["error"].toString() == sim.m_analysisStatusLabel->text()
                && !sim.m_sweepRunning && sim.m_device.mode() == 0, "specific sweep refusal and shutdown");
        sim.setAiEnabled(false);
        requireAi(AiPolicy::permissionLevel() == 2 && !sim.m_aiEnabled, "disable preserves L2 preference");
    }

    // Opt-in, bounded window for external clients. Never use the normal connect
    // or disconnect actions here: they intentionally reset device setpoints.
    static void checkAgentUsb(MainWindow &w)
    {
        QSerialPortInfo info(qEnvironmentVariable("VL_TEST_AGENT_PORT"));
        requireAi(info.vendorIdentifier() == 0x483 && info.productIdentifier() == 0x5740, "STM32 USB device");
        QObject::disconnect(&w.m_device, &DeviceSession::statusUpdated, &w, &MainWindow::onDeviceStatus);
        QObject::connect(&w.m_device, &DeviceSession::parameterWriteStarted, &w,
            [](quint16) { qFatal("Unexpected write in read-only MCP test"); });
        w.m_serial->setPort(info);
        requireAi(w.m_serial->open(QIODevice::ReadWrite), "USB open");
        w.m_serial->setDataTerminalReady(true);
        w.m_serial->setRequestToSend(true);
        w.m_device.resetTransport();
        w.updateSerialState(true);
        pump(200);
        const bool captureWaves = qEnvironmentVariableIsSet("VL_TEST_AGENT_WAVES");
        if (captureWaves) {
            w.m_settingsPermission->setCurrentIndex(1);
            w.selectNavigationMode(2);
            w.m_aiIcon->click();
            w.queryWaveCapabilities();
            pump(350);
        }
        const auto stop = qEnvironmentVariable("VL_TEST_AGENT_STOP");
        for (int i = 0; i < 180 && (stop.isEmpty() || !QFile::exists(stop)); ++i) {
            float mode, fault;
            if (!stop.isEmpty() && QFile::exists(stop + ".release")) {
                w.m_aiDisconnect->click();
                QFile::remove(stop + ".release");
            }
            requireAi(AiPolicy::permissionLevel() == int(captureWaves) && w.m_device.readParameterValue(0, &mode)
                && w.m_device.readParameterValue(0x4c, &fault), "L0 USB read");
            w.m_device.applyDeviceStatus(int(mode), int(fault));
            if (i % 10 == 0 || w.m_mcp->hasClient())
                qInfo() << "USB" << mode << fault << w.m_mcp->status() << w.m_lastAiResult;
            if (captureWaves && w.m_mcp->hasClient() && !w.m_lastAiResult.isEmpty())
                capture(w, "usb-" + w.m_mcp->clientName().remove(QRegularExpression("[^a-zA-Z0-9]")));
            pump(2000);
        }
        if (w.m_device.waveform().running())
            w.stopWaveStreaming(true);
        w.m_serial->close();
        w.updateSerialState(false);
        w.m_device.resetTransport();
        w.setAiEnabled(false);
    }

    // Opt-in bench check. Bypass the normal connect/close actions, which also
    // send setpoint resets. The only commands here are reads and stream control.
    template <class Call> static void checkUsb(MainWindow &w, Call &call)
    {
        const QString port = qEnvironmentVariable("VL_TEST_USB_PORT");
        QSerialPortInfo info(port);
        requireAi(info.vendorIdentifier() == 0x483 && info.productIdentifier() == 0x5740, "STM32 USB device");
        QObject::disconnect(&w.m_device, &DeviceSession::statusUpdated, &w, &MainWindow::onDeviceStatus);
        QObject::connect(&w.m_device, &DeviceSession::parameterWriteStarted, &w,
            [](quint16) { qFatal("Unexpected parameter write in read-only bench check"); });
        w.m_serial->setPort(info);
        requireAi(w.m_serial->open(QIODevice::ReadWrite), "USB open");
        w.m_serial->setDataTerminalReady(true);
        w.m_serial->setRequestToSend(true);
        w.m_device.resetTransport();
        w.updateSerialState(true);
        pump(200);
        float mode = 0, fault = 0;
        requireAi(w.m_device.readParameterValue(0, &mode) && w.m_device.readParameterValue(0x4c, &fault),
            "USB mode/fault");
        qInfo("USB mode=%g fault=%g", mode, fault);
        requireAi(mode == 0, "expected stopped motor");
        const auto params = call("vl_get_parameters", { { "ids", QJsonArray { 0x12a, 0x12b } } });
        qInfo().noquote() << QJsonDocument(params).toJson(QJsonDocument::Compact);
        requireAi(params.value("result").toObject()["isError"] == false, "MCP USB read");
        float current = 0;
        requireAi(w.m_device.readParameterValue(0x12a, &current), "gain baseline");
        const double candidate = current == 0.02f ? 0.01 : 0.02;
        const auto proposal = call("vl_propose_parameters",
            { { "id", 0x12a }, { "before", current }, { "value", candidate },
                { "reason", QStringLiteral("只读联调示例，未写入。") } });
        requireAi(proposal.value("result").toObject()["isError"] == false && w.m_proposals.contains(0x12a),
            "MCP gain review");
        w.invalidateGain(0x12a);
        w.m_diagnostics.clear();
        w.m_aiDiagnostics->clear();
        w.syncParameterFromDevice(0x12a, "speed kp");
        w.syncParameterFromDevice(0x12b, "speed ki");
        w.queryWaveCapabilities();
        pump(250);
        auto &stream = w.m_device.waveform();
        const auto dropped = stream.droppedSamples();
        int received = 0;
        auto count = QObject::connect(
            &stream, &WaveformStream::batchReady, &w, [&](const auto &batch) { received += batch.size(); });
        auto fresh
            = call("vl_get_telemetry", { { "channels", QJsonArray { "vbus" } }, { "duration_ms", 250 } });
        qInfo().noquote() << QJsonDocument(fresh).toJson(QJsonDocument::Compact);
        requireAi(fresh["result"].toObject()["isError"] == false && !stream.running(),
            "fresh telemetry restores pause");
        w.clearWaveData();
        received = 0;
        auto started = call("vl_start_stream", { { "channels", QJsonArray { "vbus" } } });
        requireAi(started["result"].toObject()["isError"] == false && stream.running(), "MCP stream start");
        auto live = call("vl_get_telemetry", { { "channels", QJsonArray { "vbus" } } });
        requireAi(
            live["result"].toObject()["isError"] == false && stream.running(), "preserve active stream");
        pump(1600);
        stream.publishPending();
        const auto last = stream.lastTime();
        const auto losses = stream.droppedSamples() - dropped;
        call("vl_stop_stream");
        requireAi(!stream.running(), "MCP pause");
        w.m_serial->waitForBytesWritten(100);
        pump(80);
        QObject::disconnect(count);
        qInfo("USB frames=%d time=%g dropped=%u", received, last, losses);
        requireAi(received > 1000 && last > 1, "USB stream");
        const auto history
            = call("vl_query_waveform", { { "channels", QJsonArray { w.m_math.first().key } } });
        qInfo().noquote() << QJsonDocument(history).toJson(QJsonDocument::Compact);
        requireAi(history.value("result").toObject()["isError"] == false, "math summary");
        call("vl_report_diagnosis",
            { { "summary", QStringLiteral("USB 联调 · 采集完成") },
                { "evidence",
                    QStringLiteral("%1 帧，丢样 %2 帧。已读取速度环参数与电流幅值统计，未写入设备。")
                        .arg(received)
                        .arg(losses) } });
        pump();
        capture(w, "usb-wave");
        w.m_serial->close();
        w.updateSerialState(false);
        w.m_device.resetTransport();
    }

    static void checkHover(QWidget *button)
    {
        requireAi(button && button->isVisible(), "visible AI control");
        const auto initial = button->grab().toImage();
        button->setAttribute(Qt::WA_UnderMouse, true);
        QEnterEvent enter(QPointF(5, 5), QPointF(5, 5), button->mapToGlobal(QPoint(5, 5)));
        QApplication::sendEvent(button, &enter);
        const auto hovered = button->grab().toImage();
        requireAi(initial.pixelColor(5, 5) == hovered.pixelColor(5, 5), "hover must keep background");
        button->setAttribute(Qt::WA_UnderMouse, false);
        QEvent leave(QEvent::Leave);
        QApplication::sendEvent(button, &leave);
    }

    static void chooseColor(QDialog &dlg, QString color)
    {
        for (auto *button : dlg.findChildren<QToolButton *>()) {
            if (button->property("hex").toString() == color) {
                button->click();
                return;
            }
        }
        requireAi(false, "missing swatch");
    }

    static void buildTestFormula(MainWindow &w)
    {
        QTimer::singleShot(40, &w, [&w] {
            auto *dlg = w.findChild<QDialog *>("mathEditor");
            requireAi(dlg != nullptr, "dialog visible");
            dlg->findChild<QLineEdit *>("mathUnit")->setText("A");
            dlg->findChild<QLineEdit *>("mathName")->setText("Current Magnitude");
            dlg->findChild<QLineEdit *>("mathExpression")->setText("sqrt(id^2 + iq^2)");
            auto *add = dlg->findChild<QPushButton *>("commitFormula");
            requireAi(add->isEnabled(), "valid formula");
            chooseColor(*dlg, "#087eab");
            capture(*dlg, "formula");
            auto *vars = dlg->findChild<QComboBox *>("mathVariable");
            requireAi(vars && vars->currentIndex() == -1, "variable placeholder");
            vars->showPopup();
            pump(60);
            capture(*vars->view()->window(), "variables");
            requireAi(vars->view()->isVisible(), "variable popup");
            requireAi(vars->view()->verticalScrollBar()->maximum() > 0
                    && vars->view()->verticalScrollBar()->isVisible(),
                "variable scrollbar");
            auto *scroll = vars->view()->verticalScrollBar();
            scroll->setValue(scroll->maximum());
            pump();
            capture(*vars->view()->window(), "variables-end");
            auto *expr = dlg->findChild<QLineEdit *>("mathExpression");
            const QString formula = expr->text();
            expr->clear();
            const int ref = vars->findData("[pos ref]");
            requireAi(ref >= 0, "cross-plot variable");
            vars->view()->setCurrentIndex(vars->model()->index(ref, 0));
            QKeyEvent key(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
            QApplication::sendEvent(vars->view(), &key);
            pump();
            requireAi(expr->text() == "[pos ref]" && vars->currentIndex() == -1, "insert variable");
            expr->setText(formula);
            vars->hidePopup();
            auto *side = dlg->findChild<QComboBox *>("mathAxis");
            side->showPopup();
            pump(60);
            capture(*side->view()->window(), "axis");
            side->hidePopup();
            add->click();
        });
        w.editMathChannel(0);
    }
};

void runAiIntegrationTest() { AiIntegrationTest::run(); }
