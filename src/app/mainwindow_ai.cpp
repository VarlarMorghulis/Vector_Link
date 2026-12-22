#include "mainwindow.h"
#include "aipolicy.h"
#include "channelwidgets.h"
#include <QAbstractItemView>
#include <QStyledItemDelegate>
#include <QSettings>
#include "styledmessagedialog.h"
#include <QAbstractTextDocumentLayout>
#include <QTextEdit>
#include "mcpbridge.h"
#include <QApplication>
#include <QBoxLayout>
#include <QDateTime>
#include <QDialog>
#include <QJsonArray>
#include <QPainter>
#include <QScopedValueRollback>
#include <QScrollArea>
#include <QScrollBar>
#include <QShortcut>
#include <QVariantAnimation>
#include <cmath>
#include <utility>

namespace
{
void showRunNotice(QWidget *parent, bool enabled)
{
    auto *notice = parent->findChild<QDialog *>("aiRunNotice");
    if (!enabled) {
        if (notice)
            notice->hide();
        return;
    }
    if (!notice) {
        notice = StyledMessageDialog::createNotice(parent, QStringLiteral("L2 直接控制已开启"),
            QStringLiteral("外部 Agent 可直接改参数、启动电机或扫频，无需再次确认。电机可能突然转动。\n"
                           "重启后仍保留 L2。降级或关闭 AI 不会停机。"));
        notice->setObjectName("aiRunNotice");
    }
    notice->show();
    notice->raise();
}

QIcon blackHole()
{
    // Keep the original laser artwork intact. Only this rectangle is painted.
    QImage mask
        = QImage(":/bottom_laser_opaque.png").copy(345, 910, 390, 260).convertToFormat(QImage::Format_ARGB32);
    const int bg = qRed(mask.pixel(0, 0));
    for (int y = 0; y < mask.height(); ++y) {
        auto *row = reinterpret_cast<QRgb *>(mask.scanLine(y));
        for (int x = 0; x < mask.width(); ++x) {
            int alpha = qBound(0, (qRed(row[x]) - bg) * 255 / (255 - bg), 255);
            row[x] = qRgba(16, 18, 22, alpha);
        }
    }
    QIcon icon;
    for (int size : { 39, 49, 59, 78, 117 })
        icon.addPixmap(QPixmap::fromImage(mask.scaledToWidth(size, Qt::SmoothTransformation)));
    return icon;
}

class CollapseButton final : public QPushButton
{
public:
    CollapseButton()
    {
        setFixedSize(32, 28);
        setObjectName("aiCollapse");
        setToolTip(QStringLiteral("收起"));
        setAccessibleName(toolTip());
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.translate(width() / 2., height() / 2.);
        for (int i = 0; i < 3; ++i) {
            const double x = -9 + i * 7;
            p.setPen(
                QPen(QColor(98, 104, 113, 115 + i * 60), 1.9, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.drawPolyline(QPolygonF { { x, -4.5 }, { x + 4.5, 0 }, { x, 4.5 } });
        }
    }
};

class ConnectionAction final : public QPushButton
{
public:
    ConnectionAction()
    {
        setFixedSize(30, 30);
        setCursor(Qt::PointingHandCursor);
        setAccessibleName("断开客户端");
        setToolTip("断开客户端");
        hide();
        setEnabled(false);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.translate(width() / 2., height() / 2.);
        p.setPen(Qt::NoPen);
        if (hasFocus()) {
            p.setBrush(QColor("#b2dac4"));
            p.drawEllipse(QPointF(), 13, 13);
        }
        p.setBrush(QColor("#17643f"));
        p.drawEllipse(QPointF(), 10, 10);
        p.setBrush(Qt::white);
        p.drawRoundedRect(QRectF(-4, -4, 8, 8), 1, 1);
    }
};

class PermissionDelegate final : public QStyledItemDelegate
{
public:
    explicit PermissionDelegate(QComboBox *box) : QStyledItemDelegate(box), m_box(box) {}

    QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const override { return { 268, 49 }; }

    void paint(QPainter *p, const QStyleOptionViewItem &o, const QModelIndex &idx) const override
    {
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        const auto r = o.rect.adjusted(1, 1, -1, -1);
        if (o.state & (QStyle::State_MouseOver | QStyle::State_Selected)) {
            p->setPen(Qt::NoPen);
            p->setBrush(QColor("#f5f5f5"));
            p->drawRoundedRect(r, 8, 8);
        }
        const auto accent = idx.row() == AiPolicy::Run ? QColor("#be510d") : QColor("#232323");
        auto f = o.font;
        f.setPixelSize(13);
        f.setWeight(QFont::Medium);
        p->setFont(f);
        p->setPen(accent);
        p->drawText(r.adjusted(10, 4, -27, -23), Qt::AlignVCenter, idx.data().toString());
        f.setPixelSize(12);
        f.setWeight(QFont::Normal);
        p->setFont(f);
        p->setPen(idx.row() == AiPolicy::Run ? accent : QColor("#818184"));
        p->drawText(r.adjusted(10, 23, -22, -3), Qt::AlignVCenter, idx.data(Qt::UserRole).toString());
        if (idx.row() == m_box->currentIndex()) {
            p->translate(r.right() - 15, r.center().y());
            p->setPen(QPen(accent, 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p->drawPolyline(QPolygonF { { -5, 0 }, { -1, 4 }, { 5, -4 } });
        }
        p->restore();
    }

private:
    const QComboBox *m_box;
};

class GainArrow final : public QAbstractButton
{
public:
    explicit GainArrow(QWidget *parent)
        : QAbstractButton(parent)
    {
        setFixedSize(30, 20);
        setFocusPolicy(Qt::NoFocus);
        setCursor(Qt::PointingHandCursor);
        setAccessibleName(QStringLiteral("采纳建议并写入 RAM"));
        timer.setInterval(125);
        connect(&timer, &QTimer::timeout, this, [this] {
            step = (step + 1) % 5;
            update();
        });
    }

protected:
    void showEvent(QShowEvent *) override { timer.start(); }

    void hideEvent(QHideEvent *) override { timer.stop(); }

    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        for (int i = 0; i < 3; ++i) {
            const int x = 4 + i * 8;
            p.setPen(QPen(QColor(209, 41, 43, underMouse() ? 255 : 235 - 48 * ((step + 5 - i) % 5)), 2.4,
                Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.drawPolyline(QPolygonF { { double(x), 5 }, { double(x + 5), 10 }, { double(x), 15 } });
        }
    }

private:
    QTimer timer;
    int step = 0;
};

QLabel *plain(const QString &value)
{
    auto *label = new QLabel(value);
    label->setTextFormat(Qt::PlainText);
    label->setWordWrap(true);
    label->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    return label;
}

// Keep one selectable document. Only lay out the incoming entry, even at the history limit.
QTextEdit *historyView()
{
    auto *view = new QTextEdit;
    view->setReadOnly(true);
    view->setUndoRedoEnabled(false);
    view->setFrameShape(QFrame::NoFrame);
    view->setFocusPolicy(Qt::ClickFocus);
    view->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    view->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    view->setStyleSheet("QTextEdit{color:#262626;background:transparent;border:0;font-size:13px;}");
    view->document()->setDocumentMargin(0);
    QObject::connect(view->document()->documentLayout(), &QAbstractTextDocumentLayout::documentSizeChanged,
        view, [view](const QSizeF &size) { view->setFixedHeight(qCeil(size.height())); });
    return view;
}

void prependEntry(QTextEdit *view, const QString &entry, bool first, bool evict)
{
    // Exactly two blocks per entry. Keep line breaks inside the body and treat Agent text as plain text.
    const int split = entry.indexOf('\n');
    const QString meta = split < 0 ? entry.left(8) : entry.left(split);
    QString body = split < 0 ? entry.mid(8).trimmed() : entry.mid(split + 1);
    body.replace("\r\n", "\n").replace('\r', '\n').replace('\n', QChar::LineSeparator)
        .replace(QChar::ParagraphSeparator, QChar::LineSeparator);
    QTextCursor cursor(view->document());
    cursor.beginEditBlock();
    if (first) {
        cursor.select(QTextCursor::Document);
        cursor.removeSelectedText();
    } else {
        cursor.insertBlock();
        cursor.movePosition(QTextCursor::Start);
    }
    QTextBlockFormat header;
    header.setBottomMargin(3);
    cursor.setBlockFormat(header);
    QTextCharFormat small;
    small.setForeground(QColor("#777777"));
    small.setProperty(QTextFormat::FontPixelSize, 11);
    cursor.insertText(meta, small);
    QTextBlockFormat content;
    content.setLineHeight(135, QTextBlockFormat::ProportionalHeight);
    content.setBottomMargin(14);
    cursor.insertBlock(content, QTextCharFormat());
    cursor.insertText(body);
    if (evict) {
        cursor.movePosition(QTextCursor::End);
        cursor.movePosition(QTextCursor::PreviousBlock, QTextCursor::KeepAnchor, 2);
        cursor.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
        cursor.removeSelectedText();
    }
    cursor.endEditBlock();
}

void loadEntries(QTextEdit *view, const QStringList &entries, const QString &empty)
{
    if (entries.isEmpty()) {
        view->setHtml("<span style='color:#888888'>" + empty.toHtmlEscaped() + "</span>");
        return;
    }
    // The drawer may first open after a long polling session.
    view->document()->setLayoutEnabled(false);
    for (auto it = entries.crbegin(); it != entries.crend(); ++it)
        prependEntry(view, *it, it == entries.crbegin(), false);
    view->document()->setLayoutEnabled(true);
}

QString stamp() { return QTime::currentTime().toString("HH:mm:ss   "); }

QString display(double v, int decimals) { return QString::number(v, 'f', decimals); }
}

void MainWindow::setAiEnabled(bool enabled)
{
    m_aiEnabled = enabled;
    if (enabled && !m_mcp) {
        m_mcp = new McpServer(
            this, [this](const QString &name, const QJsonObject &args) {
                const auto result = callAiTool(name, args);
                if (m_aiEnabled && m_mcp->hasClient())
                    recordAiResult(name, args, result);
                return result;
            });
        connect(m_mcp, &McpServer::statusChanged, this, &MainWindow::refreshAiStatus);
        connect(&m_device, &DeviceSession::transportReset, this, [this] {
            m_proposals.clear();
            refreshAiProposals();
        });
        connect(&m_device, &DeviceSession::parameterWriteStarted, this, &MainWindow::invalidateGain);
    }
    if (!enabled) {
        showRunNotice(this, false);
        m_lastAiResult.clear();
        m_aiResultIsProbe = false;
        m_aiExpanded = false;
        m_proposals.clear();
        m_diagnostics.clear();
        m_aiLog.clear();
        if (m_aiPanel) {
            loadEntries(m_aiDiagnostics, m_diagnostics, "暂无诊断");
            loadEntries(m_aiHistory, m_aiLog, "暂无操作");
            refreshAiFeedback();
        }
        if (m_mcp)
            refreshAiProposals();
    }
    if (m_mcp)
        m_mcp->enable(enabled && QSettings().value("ai/mcpEnabled", true).toBool());
    updateAiDock();
}

void MainWindow::updateAiDock(bool animate, bool tourPreview)
{
    if (!m_aiDock)
        return;
    // The tour can show the real drawer without starting MCP or changing access.
    if ((m_aiEnabled || tourPreview) && !m_aiIcon) {
        m_aiDock->setObjectName("aiDock");
        m_aiDock->setFixedWidth(44);
        m_aiIcon = new QPushButton(m_aiDock);
        m_aiIcon->setObjectName("aiLauncher");
        m_aiIcon->setToolTip(QStringLiteral("AI 调试助手"));
        m_aiIcon->setAccessibleName(m_aiIcon->toolTip());
        m_aiIcon->setFixedSize(43, 43);
        m_aiIcon->setIconSize(QSize(39, 39));
        m_aiIcon->setIcon(blackHole());
        m_aiIcon->setFocusPolicy(Qt::NoFocus);
        m_aiIcon->setCursor(Qt::PointingHandCursor);
        m_aiIcon->setStyleSheet("QPushButton, QPushButton:hover, QPushButton:pressed {"
                                "border:none; padding:0; background:transparent;}");
        auto *dockLayout = new QHBoxLayout(m_aiDock);
        dockLayout->setContentsMargins(0, 0, 0, 0);
        dockLayout->setSizeConstraint(QLayout::SetNoConstraint);
        dockLayout->addWidget(m_aiIcon, 0, Qt::AlignCenter);
        connect(m_aiIcon, &QPushButton::clicked, this, [this] {
            m_aiExpanded = !m_aiExpanded;
            updateAiDock(true);
        });
        auto *escape = new QShortcut(QKeySequence(Qt::Key_Escape), m_aiDock);
        connect(escape, &QShortcut::activated, this, [this] {
            if (m_aiExpanded && m_aiDock->isVisible()) {
                m_aiExpanded = false;
                updateAiDock(true);
            }
        });
        m_aiMotion = new QVariantAnimation(this);
        m_aiMotion->setDuration(220);
        m_aiMotion->setEasingCurve(QEasingCurve::OutCubic);
        connect(m_aiMotion, &QVariantAnimation::valueChanged, this,
            [this](const QVariant &value) { m_aiDock->setFixedWidth(value.toInt()); });
        connect(m_aiMotion, &QVariantAnimation::finished, this, [this] { updateAiDock(); });
    }
    const bool expanded = tourPreview || m_aiExpanded;
    const bool visible = (tourPreview || m_aiEnabled) && m_currentModeIndex >= 1 && m_currentModeIndex <= 3;
    m_aiDock->setVisible(visible);
    if (m_aiMotion)
        m_aiMotion->stop();
    // During both directions of the animation the plot toolbar must fit.
    m_workArea->setMinimumWidth(visible && (expanded || animate) ? 824 : 0);
    if (!visible)
        return;
    if (expanded && !m_aiPanel)
        createAiPanel();
    const int width = expanded ? 320 : 44;
    m_aiIcon->setVisible(!expanded && !animate);
    if (m_aiPanel)
        m_aiPanel->setVisible(expanded || animate);
    if (!animate) {
        m_aiDock->setFixedWidth(width);
        return;
    }
    m_aiMotion->setStartValue(m_aiDock->width());
    m_aiMotion->setEndValue(width);
    m_aiMotion->start();
}

QPushButton *MainWindow::createDisconnectAction()
{
    auto *action = new ConnectionAction;
    connect(action, &QPushButton::clicked, this, [this] {
        if (m_mcp)
            m_mcp->releaseClient();
    });
    return action;
}

QComboBox *MainWindow::createPermissionSelector(const QString &name)
{
    auto *permission = ChannelUi::combo(name);
    permission->setAccessibleName("AI 操作权限");
    permission->setToolTip(QStringLiteral("更改权限"));
    permission->addItem("L0  只读访问", "仅查看设备数据，可回传诊断");
    permission->addItem("L1  辅助操作", "可操作界面和采集，写入需你确认");
    permission->addItem("L2  直接控制", "可直接写入和启停电机，无需逐次确认");
    permission->setCurrentIndex(AiPolicy::permissionLevel());
    permission->view()->setMinimumWidth(290);
    permission->setItemDelegate(new PermissionDelegate(permission));
    auto styleLevel = [permission](int level) {
        const auto ink = level == AiPolicy::Run ? "#b74b0c" : "#292929";
        permission->setStyleSheet(QString(
            "QComboBox{border:none;border-radius:8px;background:transparent;color:%1;"
            "font-size:13px;padding:0 8px;combobox-popup:0;}"
            "QComboBox::drop-down{border:0;width:0px;background:transparent;}"
            "QComboBox::down-arrow{image:none;width:0px;height:0px;}").arg(ink));
        permission->ensurePolished();
        int widest = 0;
        for (int i = 0; i < permission->count(); ++i)
            widest = qMax(widest, permission->fontMetrics().horizontalAdvance(permission->itemText(i)));
        permission->setFixedSize(widest + 28, qMax(32, permission->fontMetrics().height() + 12));
    };
    styleLevel(permission->currentIndex());
    connect(permission, qOverload<int>(&QComboBox::currentIndexChanged), this, styleLevel);
    connect(permission, qOverload<int>(&QComboBox::currentIndexChanged), this, &MainWindow::changeAiPermission);
    return permission;
}

void MainWindow::createAiPanel()
{
    m_aiPanel = new QFrame(m_aiDock);
    m_aiPanel->setObjectName("aiPanel");
    m_aiPanel->setFixedWidth(320);
    m_aiPanel->setStyleSheet(
        "#aiPanel{border-left:1px solid #e8e8e8;background:white;}"
        "#aiPanel QPushButton{background:#f4f4f4;color:#333;border:none;border-radius:8px;padding:6px 10px;}"
        "#aiPanel QPushButton:hover{background:#eaeaea;}"
        "#aiPanel QLabel{color:#262626;background:transparent;font-size:13px;}"
        "#aiPanel QLabel[heading=true]{font-weight:600;padding-top:5px;}"
        "#aiPanel QPushButton#clearAiLog{background:transparent;border:none;padding:0;}");
    static_cast<QHBoxLayout *>(m_aiDock->layout())->addWidget(m_aiPanel, 1, Qt::AlignLeft);
    auto *layout = new QVBoxLayout(m_aiPanel);
    layout->setContentsMargins(15, 10, 15, 9);
    layout->setSpacing(10);
    auto *top = new QHBoxLayout;
    top->setSpacing(4);
    auto *logo = new QPushButton;
    logo->setIcon(m_aiIcon->icon());
    logo->setIconSize(QSize(29, 25));
    logo->setObjectName("aiHeaderLogo");
    logo->setStyleSheet(m_aiIcon->styleSheet());
    logo->setToolTip("收起");
    QPushButton *close = new CollapseButton;
    for (auto *button : { logo, close }) {
        button->setCursor(Qt::PointingHandCursor);
        button->setFocusPolicy(Qt::NoFocus);
        connect(button, &QPushButton::clicked, m_aiIcon, &QPushButton::click);
    }
    top->addWidget(logo);
    auto *title = new QLabel("AI 调试助手");
    title->setStyleSheet("font-weight:600;font-size:15px;");
    top->addWidget(title, 1);
    top->addWidget(close);
    layout->addLayout(top);

    auto *connection = new QFrame;
    connection->setObjectName("aiConnection");
    auto *row = new QHBoxLayout(connection);
    row->setContentsMargins(12, 8, 8, 8);
    m_aiPanelStatus = plain({});
    m_aiPanelStatus->setObjectName("aiConnectionStatus");
    row->addWidget(m_aiPanelStatus, 1);
    auto *release = createDisconnectAction();
    release->setObjectName("releaseAiClient");
    row->addWidget(release);
    layout->addWidget(connection);

    auto *latest = new QFrame;
    latest->setObjectName("latestFeedback");
    latest->setStyleSheet("#latestFeedback{background:#f6f6f6;border-radius:12px;}");
    auto *feedback = new QVBoxLayout(latest);
    feedback->setContentsMargins(12, 10, 12, 12);
    feedback->setSpacing(5);
    auto *info = new QHBoxLayout;
    auto *resultHeading = new QLabel("最新反馈");
    resultHeading->setStyleSheet("font-weight:600;");
    info->addWidget(resultHeading);
    m_aiResultMeta = plain({});
    m_aiResultMeta->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    m_aiResultMeta->setStyleSheet("font-size:11px;color:#707070;");
    info->addWidget(m_aiResultMeta, 1);
    feedback->addLayout(info);
    m_aiResult = plain({});
    m_aiResult->setObjectName("aiLatestResult");
    m_aiResult->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_aiResult->setMaximumHeight(96);
    feedback->addWidget(m_aiResult);
    layout->addWidget(latest);

    auto *scroll = new QScrollArea;
    scroll->setObjectName("aiScroll");
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *body = new QWidget;
    auto *feed = new QVBoxLayout(body);
    feed->setSpacing(9);
    feed->setContentsMargins(4, 0, 8, 2);
    auto section = [feed](const QString &text) {
        if (feed->count()) {
            auto *rule = new QFrame;
            rule->setFixedHeight(1);
            rule->setStyleSheet("background:#eeeeee;border:0;");
            feed->addWidget(rule);
        }
        auto *heading = new QLabel(text);
        heading->setProperty("heading", true);
        feed->addWidget(heading);
    };
    section("诊断记录");
    m_aiDiagnostics = historyView();
    feed->addWidget(m_aiDiagnostics);
    section("参数建议");
    m_aiList = new QVBoxLayout;
    feed->addLayout(m_aiList);
    section("操作记录");
    m_aiHistory = historyView();
    feed->addWidget(m_aiHistory);
    feed->addStretch();
    scroll->setWidget(body);
    layout->addWidget(scroll, 1);

    auto *footer = new QHBoxLayout;
    m_panelPermission = createPermissionSelector("aiPanelPermission");
    footer->addWidget(m_panelPermission);
    footer->addStretch();
    m_clearAiLog = new QPushButton;
    m_clearAiLog->setFixedSize(28, 28);
    m_clearAiLog->setIcon(m_topClearFaultButton->icon());
    m_clearAiLog->setIconSize(m_topClearFaultButton->iconSize());
    m_clearAiLog->setObjectName("clearAiLog");
    m_clearAiLog->setAccessibleName("清除操作记录");
    m_clearAiLog->setToolTip("清除操作记录");
    m_clearAiLog->setCursor(Qt::PointingHandCursor);
    connect(m_clearAiLog, &QPushButton::clicked, this, [this] {
        m_aiLog.clear();
        loadEntries(m_aiHistory, m_aiLog, "暂无操作");
        m_clearAiLog->setEnabled(false);
    });
    footer->addWidget(m_clearAiLog, 0, Qt::AlignTop);
    layout->addLayout(footer);
    loadEntries(m_aiDiagnostics, m_diagnostics, "暂无诊断");
    loadEntries(m_aiHistory, m_aiLog, "暂无操作");
    refreshAiStatus();
    refreshAiFeedback();
    refreshAiProposals();
}

void MainWindow::changeAiPermission(int level)
{
    if (AiPolicy::permissionLevel() == level)
        return;
    QSettings().setValue("ai/permissionLevelV2", level);
    if (m_settingsPermission->currentIndex() != level)
        m_settingsPermission->setCurrentIndex(level);
    if (m_panelPermission)
        m_panelPermission->setCurrentIndex(level);
    showRunNotice(this, level == AiPolicy::Run && m_aiEnabled);
    if (level < AiPolicy::Assist) {
        m_proposals.clear();
        refreshAiProposals();
    }
}

void MainWindow::bindGainEditors(QWidget *root)
{
    for (auto *input : root->findChildren<QLineEdit *>()) {
        const int id = input->property("gainParamId").toInt();
        if (!GainProposal::descriptor(id))
            continue;
        connect(input, &QLineEdit::textEdited, this, [this, id] { invalidateGain(id); });
    }
}

void MainWindow::invalidateGain(int id)
{
    bool changed = m_proposals.remove(id);
    if ((id >= 0x101 && id <= 0x103) || id == 0x128 || id == 0)
        for (int i = 0x124; i <= 0x127; ++i)
            changed |= m_proposals.remove(i) > 0;
    if (changed)
        refreshAiProposals();
}

void MainWindow::addAiEntry(const QString &entry, bool diagnosis)
{
    auto &entries = diagnosis ? m_diagnostics : m_aiLog;
    auto *view = diagnosis ? m_aiDiagnostics : m_aiHistory;
    const int capacity = diagnosis ? 30 : 80;
    const bool evict = entries.size() == capacity;
    if (view)
        prependEntry(view, entry, entries.isEmpty(), evict);
    if (evict)
        entries.removeLast();
    entries.prepend(entry);
    if (!diagnosis && m_clearAiLog)
        m_clearAiLog->setEnabled(true);
}

void MainWindow::recordAiResult(const QString &tool, const QJsonObject &args, const QJsonObject &result)
{
    const bool failed = result.contains("error");
    const bool probe = tool == "vl_get_ui_state" || tool == "vl_get_status";
    const bool readback = tool == "vl_query_waveform" || tool == "vl_get_telemetry"
        || tool == "vl_get_parameters" || tool == "vl_get_bode";
    if (!failed) {
        if (tool == "vl_get_parameters" && !args.contains("ids"))
            return;
        if (probe && !m_lastAiResult.isEmpty() && (!m_aiResultIsProbe || tool == "vl_get_ui_state"))
            return;
    }
    const auto keys = [](const QJsonArray &items) {
        QStringList list;
        for (const auto &v : items)
            list << v.toString();
        return list.join("、");
    };
    const auto action = args.value("action").toString();
    const auto channels = keys(args.value("channels").toArray());
    const auto stream = result.value("streaming").toBool() ? QStringLiteral("采集中") : QStringLiteral("未采集");
    QString text;
    if (failed) {
        text = "未完成 · " + tool.mid(3) + "\n" + result.value("error").toString();
    } else if (tool == "vl_report_diagnosis") {
        text = args.value("summary").toString().simplified();
    } else if (tool == "vl_get_status") {
        text = result.value("connected").toBool()
            ? QString("USB 已连接 · 模式 %1 · 故障码 %2 · %3")
                  .arg(result.value("mode").toInt()).arg(result.value("fault").toInt()).arg(stream)
            : QStringLiteral("USB 未连接");
    } else if (tool == "vl_get_ui_state") {
        text = QString("已同步界面 · L%1 · %2").arg(result.value("permission_level").toInt()).arg(stream);
    } else if (tool == "vl_get_telemetry" || tool == "vl_query_waveform") {
        const auto series = result.value("series").toObject();
        QStringList values;
        for (auto it = series.begin(); it != series.end() && values.size() < 2; ++it) {
            const auto row = it.value().toObject();
            QString label = it.key();
            for (const auto &channel : std::as_const(m_math))
                if (channel.key == it.key())
                    label = channel.name;
            values << label + " " + QString::number(row.value("mean").toDouble(), 'g', 5)
                + " " + row.value("unit").toString();
        }
        text = "均值 · " + values.join("，");
        if (series.size() > values.size())
            text += QString(" 等 %1 路").arg(series.size());
    } else if (tool == "vl_get_parameters") {
        const auto rows = result.value("parameters").toArray();
        if (rows.size() > 2)
            text = QString("已回读 %1 项参数").arg(rows.size());
        else {
            QStringList values;
            for (const auto &v : rows) {
                auto row = v.toObject();
                values << row.value("name").toString() + " " + QString::number(row.value("value").toDouble(), 'g', 6)
                    + " " + row.value("unit").toString();
            }
            text = "设备回读 · " + values.join("，");
        }
    } else if (tool == "vl_start_stream") {
        text = "已开启波形采集 · " + keys(result.value("sources").toArray());
    } else if (tool == "vl_stop_stream") {
        text = "波形采集已暂停";
    } else if (tool == "vl_configure_channels") {
        text = (action == "remove" ? "已移除通道 · " : action == "replace" ? "已替换通道 · " : "已添加通道 · ") + channels;
    } else if (tool == "vl_manage_math_channel") {
        static const QHash<QString, QString> verbs { {"create","创建"}, {"edit","修改"}, {"show","显示"},
            {"hide","隐藏"}, {"delete","删除"} };
        text = "已" + verbs.value(action) + "数学通道 · " + result.value("name").toString(args.value("key").toString());
        if (args.contains("expression"))
            text += " = " + args.value("expression").toString();
    } else if (tool == "vl_get_bode") {
        text = QString("已读取扫频结果 · %1 个频点").arg(result.value("count").toInt());
    } else if (tool == "vl_propose_parameters") {
        text = result.value("name").toString() + " · 建议待采纳，尚未写入";
    } else if (tool == "vl_set_mode_parameter" || tool == "vl_set_current_ref") {
        text = "已写入并回读 · " + result.value("field").toString() + " "
            + QString::number(result.value("value").toDouble(), 'g', 6) + " " + result.value("unit").toString();
    } else if (tool == "vl_request_run") {
        text = "已提交启动请求 · " + args.value("mode").toString();
    } else if (tool == "vl_stop_run") {
        text = result.value("stopped").toBool() ? "已确认停机" : "已提交停止请求";
    } else {
        // Skip routine discovery, navigation and styling.
        return;
    }
    const auto prefix = stamp() + m_mcp->clientName();
    const auto entry = prefix + "\n" + text.left(1500);
    // Successful reads update the live summary only. Keep actions, failures and diagnoses separate.
    if (failed && (probe || readback) && m_lastAiResult.mid(8) == entry.mid(8))
        return;
    m_aiResultIsProbe = probe && !failed;
    if (failed || (!probe && !readback && tool != "vl_report_diagnosis"))
        addAiEntry(entry);
    m_lastAiResult = entry;
    refreshAiFeedback();
}

void MainWindow::refreshAiStatus()
{
    const QString status = m_mcp ? m_mcp->status() : QStringLiteral("未启用");
    const bool connected = m_mcp && m_mcp->hasClient();
    if (connected && !m_aiWasConnected) {
        m_aiResultIsProbe = false;
        m_lastAiResult.clear();
        refreshAiFeedback();
    }
    m_aiWasConnected = connected;
    const bool active = connected || (m_mcp && m_mcp->recentlyActive());
    const auto ink = active ? "#205f42" : "#626262";
    const auto background = active ? "#e2f6e9" : "#f3f3f3";
    m_aiStatus->setText(status);
    m_aiStatus->setStyleSheet(QString("color:%1; background:%2; padding:5px 10px; border-radius:9px;")
        .arg(ink, background));
    m_aiDisconnect->setVisible(connected);
    m_aiDisconnect->setEnabled(connected);
    if (!m_aiPanel)
        return;
    m_aiPanelStatus->parentWidget()->setStyleSheet(
        QString("#aiConnection{background:%1;border-radius:11px;}").arg(background));
    m_aiPanelStatus->setStyleSheet(QString("color:%1;background:transparent;").arg(ink));
    m_aiPanelStatus->setText("MCP   ·   " + status);
    auto *release = m_aiPanel->findChild<QPushButton *>("releaseAiClient");
    release->setVisible(connected);
    release->setEnabled(connected);
}

void MainWindow::refreshAiProposals()
{
    for (auto *input : findChildren<QLineEdit *>()) {
        const int id = input->property("gainParamId").toInt();
        const auto *d = GainProposal::descriptor(id);
        if (!d)
            continue;
        auto *frame = input->parentWidget();
        auto *badge = frame->findChild<QWidget *>("gainSuggestion", Qt::FindDirectChildrenOnly);
        if (!m_proposals.contains(id)) {
            if (badge)
                badge->hide();
            continue;
        }
        if (!badge) {
            badge = new QWidget(frame);
            badge->setObjectName("gainSuggestion");
            badge->setStyleSheet("background:transparent;");
            badge->setFixedHeight(20);
            auto *box = new QHBoxLayout(badge);
            box->setContentsMargins(0, 0, 0, 0);
            box->setSpacing(1);
            auto *arrow = new GainArrow(badge);
            arrow->setObjectName("acceptGainArrow");
            auto *label = new QLabel(badge);
            label->setStyleSheet("color:#81868d;background:transparent;");
            box->addWidget(arrow);
            box->addWidget(label);
            static_cast<QHBoxLayout *>(frame->layout())->insertWidget(1, badge, 0, Qt::AlignVCenter);
            connect(arrow, &QAbstractButton::clicked, this, [this, id] { acceptGain(id); });
        }
        const auto p = m_proposals.value(id);
        badge->findChild<QLabel *>()->setText(display(p.value, d->decimals));
        badge->setToolTip(QStringLiteral("采纳并写入 RAM"));
        badge->show();
    }
    if (!m_aiPanel)
        return;
    while (auto *item = m_aiList->takeAt(0)) {
        item->widget()->hide();
        item->widget()->deleteLater();
        delete item;
    }
    if (m_proposals.isEmpty()) {
        auto *empty = plain("暂无待处理建议");
        empty->setStyleSheet("color:#888888;");
        m_aiList->addWidget(empty);
    }
    for (const auto &p : std::as_const(m_proposals)) {
        const auto *d = GainProposal::descriptor(p.id);
        auto *card = new QFrame;
        card->setStyleSheet("QFrame#proposal{background:#f6f6f6;border:none;border-radius:10px;}");
        card->setObjectName("proposal");
        auto *box = new QVBoxLayout(card);
        box->addWidget(plain(QString::fromUtf8(d->name) + "    " + display(p.before, d->decimals) + "  →  "
            + display(p.value, d->decimals)));
        box->addWidget(plain(p.reason));
        auto *row = new QHBoxLayout;
        auto *go = new QPushButton(QStringLiteral("定位参数"));
        auto *ignore = new QPushButton(QStringLiteral("忽略"));
        go->setFocusPolicy(Qt::NoFocus);
        ignore->setFocusPolicy(Qt::NoFocus);
        row->addWidget(go);
        row->addWidget(ignore);
        row->addStretch();
        box->addLayout(row);
        connect(go, &QPushButton::clicked, this, [this, id = p.id] { locateGain(id); });
        connect(ignore, &QPushButton::clicked, this, [this, id = p.id] {
            addAiEntry(stamp() + QStringLiteral("已忽略 ") + GainProposal::descriptor(id)->name);
            invalidateGain(id);
        });
        m_aiList->addWidget(card);
    }
}

void MainWindow::refreshAiFeedback()
{
    if (!m_aiPanel)
        return;
    m_clearAiLog->setEnabled(!m_aiLog.isEmpty());
    const auto meta = m_lastAiResult.section('\n', 0, 0);
    const auto latest = m_lastAiResult.isEmpty() ? QStringLiteral("等待外部 Agent 操作或回传结论")
                                                  : m_lastAiResult.section('\n', 1);
    const QString elidedMeta = m_aiResultMeta->fontMetrics().elidedText(meta, Qt::ElideRight, 175);
    m_aiResultMeta->setText(elidedMeta);
    m_aiResultMeta->setToolTip(elidedMeta == meta ? QString() : meta);
    const bool truncatedLatest = latest.size() > 80;
    m_aiResult->setText(truncatedLatest ? latest.left(79) + "…" : latest);
    m_aiResult->setToolTip(truncatedLatest ? latest : QString());
}

void MainWindow::locateGain(quint16 id)
{
    selectNavigationMode(2);
    const int target = id <= 0x127 ? 0 : id <= 0x12b ? 1 : 2;
    for (auto *button : m_leftPanel->findChildren<QPushButton *>()) {
        const auto index = button->property("debugTab");
        if (index.isValid() && index.toInt() == target) {
            button->click();
            break;
        }
    }
    m_workScroll->horizontalScrollBar()->setValue(0);
    for (auto *input : m_leftPanel->findChildren<QLineEdit *>()) {
        if (input->property("gainParamId").toInt() != id || !input->isVisible())
            continue;
        for (auto *scroll : m_leftPanel->findChildren<QScrollArea *>())
            if (scroll->isAncestorOf(input))
                scroll->ensureWidgetVisible(input);
    }
}

void MainWindow::acceptGain(quint16 id)
{
    if (m_aiBusy || AiPolicy::permissionLevel() < AiPolicy::Assist || !m_proposals.contains(id))
        return;
    const auto p = m_proposals.value(id);
    QScopedValueRollback<bool> guard(m_aiBusy, true);
    auto ready = [this, id] {
        if (!m_aiEnabled || AiPolicy::permissionLevel() < AiPolicy::Assist || !m_proposals.contains(id) || m_sweepRunning
            || m_firmwareUploadActive || m_serialCloseInProgress || !m_serialConnectionEstablished
            || !m_paramUploadAllButton->isEnabled())
            return false;
        for (auto *edit : findChildren<QLineEdit *>())
            if (edit->hasFocus() && edit->isModified())
                return false;
        return true;
    };
    float actual = 0;
    const QString error = p.apply(m_device, ready, actual);
    const auto *d = GainProposal::descriptor(id);
    m_proposals.remove(id);
    if (error.isEmpty())
        syncParameterUiValueByKey(QString::fromUtf8(d->name).toLower(), actual);
    addAiEntry(stamp() + QString::fromUtf8(d->name) + "  "
        + (error.isEmpty() ? QStringLiteral("已回读 RAM  ") + display(actual, d->decimals) : error));
    if (!error.isEmpty())
        StyledMessageDialog::warning(this, QStringLiteral("参数未确认"), error);
    refreshAiProposals();
}
