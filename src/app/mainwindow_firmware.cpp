#include "mainwindow.h"
#include "firmwareupdater.h"
#include "styledmessagedialog.h"

#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QIcon>
#include <QIconEngine>
#include <QImage>
#include <QLabel>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QProgressBar>
#include <QPushButton>
#include <QSaveFile>
#include <QScrollArea>
#include <QSize>
#include <QStandardPaths>
#include <QStyle>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

namespace {

constexpr const char *EmbeddedFirmwarePath = ":/firmwares/Vector Mini G431 2026-12.hex";
constexpr const char *CachedFirmwareName = "Vector Mini G431 2026-12.hex";

enum class FirmwareGlyph
{
    ImportHex,
    Reload,
    Chip,
    Remove,
    Flash,
    Stop,
};

class FirmwareGlyphEngine final : public QIconEngine
{
public:
    FirmwareGlyphEngine(FirmwareGlyph glyph, bool lightOnDark = false)
        : m_glyph(glyph)
        , m_lightOnDark(lightOnDark)
    {
    }

    QIconEngine *clone() const override
    {
        return new FirmwareGlyphEngine(m_glyph, m_lightOnDark);
    }

    QPixmap pixmap(const QSize &size, QIcon::Mode mode, QIcon::State state) override
    {
        return scaledPixmap(size, mode, state, 1.0);
    }

    QPixmap scaledPixmap(const QSize &size, QIcon::Mode mode, QIcon::State state, qreal scale) override
    {
        const qreal effectiveScale = scale > 0.0 ? scale : 1.0;
        const QSize pixelSize(qMax(1, size.width()), qMax(1, size.height()));
        QImage image(pixelSize, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        {
            QPainter painter(&image);
            paint(&painter, QRect(QPoint(0, 0), pixelSize), mode, state);
        }
        QPixmap pm = QPixmap::fromImage(image);
        pm.setDevicePixelRatio(effectiveScale);
        return pm;
    }

    void paint(QPainter *painter, const QRect &rect, QIcon::Mode mode, QIcon::State) override
    {
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing, true);
        const qreal side = qMin(rect.width(), rect.height());
        painter->translate(rect.x() + (rect.width() - side) * 0.5,
                           rect.y() + (rect.height() - side) * 0.5);
        painter->scale(side / 16.0, side / 16.0);

        QColor ink;
        if (m_lightOnDark) {
            ink = mode == QIcon::Disabled ? QColor(QStringLiteral("#9ca3af"))
                                          : QColor(QStringLiteral("#ffffff"));
        } else {
            ink = mode == QIcon::Disabled ? QColor(QStringLiteral("#b4b8bf"))
                                          : QColor(QStringLiteral("#374151"));
        }

        painter->setPen(QPen(ink, 1.35, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter->setBrush(Qt::NoBrush);

        switch (m_glyph) {
        case FirmwareGlyph::ImportHex: {
            QPainterPath p;
            p.moveTo(2.4, 4.4);
            p.quadTo(2.4, 3.2, 3.6, 3.2);
            p.lineTo(6.4, 3.2);
            p.lineTo(7.8, 4.8);
            p.lineTo(12.4, 4.8);
            p.quadTo(13.6, 4.8, 13.6, 6.0);
            p.lineTo(13.6, 11.8);
            p.quadTo(13.6, 13.0, 12.4, 13.0);
            p.lineTo(3.6, 13.0);
            p.quadTo(2.4, 13.0, 2.4, 11.8);
            p.closeSubpath();
            p.moveTo(8.0, 7.1);
            p.lineTo(8.0, 10.7);
            p.moveTo(6.2, 8.9);
            p.lineTo(9.8, 8.9);
            painter->drawPath(p);
            break;
        }
        case FirmwareGlyph::Reload: {
            painter->drawArc(QRectF(2.8, 2.8, 10.4, 10.4), 35 * 16, 290 * 16);
            QPainterPath head;
            head.moveTo(10.6, 2.4);
            head.lineTo(13.4, 3.0);
            head.lineTo(12.7, 5.8);
            painter->drawPath(head);
            break;
        }
        case FirmwareGlyph::Chip: {
            painter->drawRoundedRect(QRectF(4.4, 4.4, 7.2, 7.2), 1.4, 1.4);
            QPainterPath pins;
            for (qreal v : {6.4, 9.6}) {
                pins.moveTo(v, 2.2);
                pins.lineTo(v, 4.4);
                pins.moveTo(v, 11.6);
                pins.lineTo(v, 13.8);
                pins.moveTo(2.2, v);
                pins.lineTo(4.4, v);
                pins.moveTo(11.6, v);
                pins.lineTo(13.8, v);
            }
            painter->drawPath(pins);
            break;
        }
        case FirmwareGlyph::Remove: {
            painter->setPen(QPen(ink, 1.35, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            painter->drawLine(QPointF(4.8, 4.8), QPointF(11.2, 11.2));
            painter->drawLine(QPointF(11.2, 4.8), QPointF(4.8, 11.2));
            break;
        }
        case FirmwareGlyph::Flash: {
            QPainterPath p;
            p.moveTo(8.0, 2.4);
            p.lineTo(8.0, 10.2);
            p.moveTo(5.0, 7.4);
            p.lineTo(8.0, 10.4);
            p.lineTo(11.0, 7.4);
            p.moveTo(2.8, 10.8);
            p.lineTo(2.8, 12.6);
            p.quadTo(2.8, 13.4, 3.6, 13.4);
            p.lineTo(12.4, 13.4);
            p.quadTo(13.2, 13.4, 13.2, 12.6);
            p.lineTo(13.2, 10.8);
            painter->drawPath(p);
            break;
        }
        case FirmwareGlyph::Stop: {
            painter->setPen(Qt::NoPen);
            painter->setBrush(ink);
            painter->drawRoundedRect(QRectF(4.5, 4.5, 7.0, 7.0), 1.4, 1.4);
            break;
        }
        }
        painter->restore();
    }

private:
    FirmwareGlyph m_glyph;
    bool m_lightOnDark = false;
};

struct FirmwareEntry
{
    QString name;
    QString path;
    bool builtIn = false;
    bool valid = false;
    FirmwareUpdater::FirmwareImageInfo info;
    QString error;
};

class FirmwareStore final : public QObject
{
public:
    explicit FirmwareStore(QObject *parent)
        : QObject(parent)
    {
        setObjectName(QStringLiteral("firmwareStore"));
    }

    QVector<FirmwareEntry> entries;
};

QVector<FirmwareEntry> &firmwareRegistry(QWidget *panel)
{
    static QVector<FirmwareEntry> fallback;
    if (!panel)
        return fallback;
    auto *store = static_cast<FirmwareStore *>(
        panel->findChild<QObject *>(QStringLiteral("firmwareStore"), Qt::FindDirectChildrenOnly));
    if (!store)
        store = new FirmwareStore(panel);
    return store->entries;
}

QString formatKb(quint32 bytes)
{
    return QStringLiteral("%1 KB").arg(double(bytes) / 1024.0, 0, 'f', 1);
}

QString formatHex32(quint32 value)
{
    return QStringLiteral("0x") + QStringLiteral("%1").arg(value, 8, 16, QLatin1Char('0')).toUpper();
}

void repolish(QWidget *w)
{
    if (!w)
        return;
    w->style()->unpolish(w);
    w->style()->polish(w);
    w->update();
}

class FirmwareStageStepper final : public QWidget
{
public:
    enum class StageState
    {
        Pending,
        Active,
        Done,
        Failed
    };

    explicit FirmwareStageStepper(QWidget *parent = nullptr)
        : QWidget(parent)
    {
        setFixedHeight(54);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        reset();
    }

    void reset()
    {
        m_states = {StageState::Pending, StageState::Pending, StageState::Pending, StageState::Pending};
        update();
    }

    void setStageProgress(int activeStage, bool allDone, bool failed)
    {
        for (int i = 0; i < 4; ++i) {
            if (allDone) {
                m_states[i] = StageState::Done;
            } else if (i < activeStage) {
                m_states[i] = StageState::Done;
            } else if (i == activeStage) {
                m_states[i] = failed ? StageState::Failed : StageState::Active;
            } else {
                m_states[i] = StageState::Pending;
            }
        }
        update();
    }

    int activeOrFailedStage() const
    {
        for (int i = 0; i < 4; ++i) {
            if (m_states[i] == StageState::Active || m_states[i] == StageState::Failed)
                return i;
        }
        return 0;
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        static const QStringList Labels = {
            QStringLiteral("Verify"),
            QStringLiteral("Bootloader"),
            QStringLiteral("Write"),
            QStringLiteral("Reboot")
        };

        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);

        const int count = Labels.size();
        const qreal marginX = 48.0;
        const qreal usable = qMax(1.0, width() - marginX * 2.0);
        const qreal stepX = usable / (count - 1);
        const qreal cy = 16.0;
        const qreal r = 10.0;

        // Connector tracks between step nodes.
        for (int i = 0; i < count - 1; ++i) {
            const qreal x1 = marginX + i * stepX + r + 5.0;
            const qreal x2 = marginX + (i + 1) * stepX - r - 5.0;
            if (x2 <= x1)
                continue;
            const bool completed = m_states[i] == StageState::Done;
            p.setPen(QPen(completed ? QColor(QStringLiteral("#205f42")) : QColor(QStringLiteral("#e5e7eb")),
                          1.5,
                          Qt::SolidLine,
                          Qt::RoundCap));
            p.drawLine(QPointF(x1, cy), QPointF(x2, cy));
        }

        QFont numFont = font();
        numFont.setPixelSize(11);
        numFont.setWeight(QFont::DemiBold);

        QFont labelFont = font();
        labelFont.setPixelSize(12);

        for (int i = 0; i < count; ++i) {
            const qreal cx = marginX + i * stepX;
            const StageState st = m_states[i];

            if (st == StageState::Done) {
                p.setPen(Qt::NoPen);
                p.setBrush(QColor(QStringLiteral("#e2f6e9")));
                p.drawEllipse(QPointF(cx, cy), r, r);
                p.setPen(QPen(QColor(QStringLiteral("#205f42")), 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
                p.drawPolyline(QPolygonF{{cx - 3.6, cy + 0.2}, {cx - 0.8, cy + 3.0}, {cx + 4.0, cy - 2.6}});
            } else if (st == StageState::Active) {
                p.setPen(Qt::NoPen);
                p.setBrush(QColor(QStringLiteral("#212121")));
                p.drawEllipse(QPointF(cx, cy), r, r);
                p.setFont(numFont);
                p.setPen(Qt::white);
                p.drawText(QRectF(cx - r, cy - r, r * 2.0, r * 2.0), Qt::AlignCenter, QString::number(i + 1));
            } else if (st == StageState::Failed) {
                p.setPen(Qt::NoPen);
                p.setBrush(QColor(QStringLiteral("#fef2f2")));
                p.drawEllipse(QPointF(cx, cy), r, r);
                p.setPen(QPen(QColor(QStringLiteral("#dc2626")), 1.6, Qt::SolidLine, Qt::RoundCap));
                p.drawLine(QPointF(cx - 3.2, cy - 3.2), QPointF(cx + 3.2, cy + 3.2));
                p.drawLine(QPointF(cx + 3.2, cy - 3.2), QPointF(cx - 3.2, cy + 3.2));
            } else {
                p.setPen(QPen(QColor(QStringLiteral("#d4d4d8")), 1.25));
                p.setBrush(Qt::white);
                p.drawEllipse(QPointF(cx, cy), r, r);
                p.setFont(numFont);
                p.setPen(QColor(QStringLiteral("#8a8f98")));
                p.drawText(QRectF(cx - r, cy - r, r * 2.0, r * 2.0), Qt::AlignCenter, QString::number(i + 1));
            }

            labelFont.setWeight(st == StageState::Active ? QFont::DemiBold : QFont::Normal);
            p.setFont(labelFont);
            if (st == StageState::Active)
                p.setPen(QColor(QStringLiteral("#1c1c1c")));
            else if (st == StageState::Done)
                p.setPen(QColor(QStringLiteral("#205f42")));
            else if (st == StageState::Failed)
                p.setPen(QColor(QStringLiteral("#b91c1c")));
            else
                p.setPen(QColor(QStringLiteral("#818184")));

            p.drawText(QRectF(cx - 46.0, cy + r + 5.0, 92.0, 18.0), Qt::AlignCenter, Labels[i]);
        }
    }

private:
    QVector<StageState> m_states;
};

class CheckIndicator final : public QWidget
{
public:
    explicit CheckIndicator(bool visibleCheck, QWidget *parent = nullptr)
        : QWidget(parent)
        , m_checked(visibleCheck)
    {
        setFixedSize(18, 18);
        setAttribute(Qt::WA_TransparentForMouseEvents, true);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        if (!m_checked)
            return;
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setPen(QPen(QColor(QStringLiteral("#202020")), 1.65, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPolyline(QPolygonF{{4.0, 9.2}, {7.5, 12.6}, {14.0, 5.5}});
    }

private:
    bool m_checked = false;
};

class FirmwareRowWidget final : public QFrame
{
public:
    FirmwareRowWidget(const FirmwareEntry &entry,
                      bool selected,
                      std::function<void()> onSelect,
                      std::function<void()> onRemove,
                      QWidget *parent = nullptr)
        : QFrame(parent)
        , m_onSelect(std::move(onSelect))
    {
        setObjectName(QStringLiteral("firmwareItemRow"));
        setProperty("selected", selected);
        setCursor(Qt::PointingHandCursor);
        setFixedHeight(52);

        auto *row = new QHBoxLayout(this);
        row->setContentsMargins(12, 6, 10, 6);
        row->setSpacing(10);

        auto *iconLabel = new QLabel(this);
        iconLabel->setFixedSize(20, 20);
        iconLabel->setAlignment(Qt::AlignCenter);
        iconLabel->setAttribute(Qt::WA_TransparentForMouseEvents, true);
        iconLabel->setStyleSheet(QStringLiteral("background: transparent; border: none;"));
        const QIcon chipIcon(new FirmwareGlyphEngine(FirmwareGlyph::Chip, false));
        iconLabel->setPixmap(chipIcon.pixmap(QSize(18, 18), selected ? QIcon::Normal : QIcon::Disabled));
        row->addWidget(iconLabel, 0, Qt::AlignVCenter);

        auto *textStack = new QVBoxLayout;
        textStack->setContentsMargins(0, 0, 0, 0);
        textStack->setSpacing(2);

        auto *title = new QLabel(entry.name, this);
        title->setObjectName(QStringLiteral("firmwareItemTitle"));
        title->setAttribute(Qt::WA_TransparentForMouseEvents, true);
        textStack->addWidget(title);

        const QString subtitleText = entry.valid
                                         ? QStringLiteral("应用镜像 · %1").arg(formatKb(entry.info.imageBytes))
                                         : (entry.error.isEmpty() ? QStringLiteral("无效的 HEX 镜像") : entry.error);
        auto *subtitle = new QLabel(subtitleText, this);
        subtitle->setObjectName(QStringLiteral("firmwareItemSub"));
        subtitle->setProperty("tone", entry.valid ? QStringLiteral("normal") : QStringLiteral("error"));
        subtitle->setAttribute(Qt::WA_TransparentForMouseEvents, true);
        textStack->addWidget(subtitle);

        row->addLayout(textStack, 1);

        auto *tag = new QLabel(entry.builtIn ? QStringLiteral("内置") : QStringLiteral("本地"), this);
        tag->setObjectName(QStringLiteral("firmwareItemTag"));
        tag->setProperty("kind", entry.builtIn ? QStringLiteral("builtin") : QStringLiteral("local"));
        tag->setAttribute(Qt::WA_TransparentForMouseEvents, true);
        row->addWidget(tag, 0, Qt::AlignVCenter);

        row->addWidget(new CheckIndicator(selected, this), 0, Qt::AlignVCenter);

        if (!entry.builtIn && onRemove) {
            auto *removeBtn = new QPushButton(this);
            removeBtn->setObjectName(QStringLiteral("firmwareRowRemove"));
            removeBtn->setFixedSize(24, 24);
            removeBtn->setCursor(Qt::PointingHandCursor);
            removeBtn->setFocusPolicy(Qt::NoFocus);
            removeBtn->setIcon(QIcon(new FirmwareGlyphEngine(FirmwareGlyph::Remove, false)));
            removeBtn->setIconSize(QSize(14, 14));
            removeBtn->setToolTip(QStringLiteral("移除"));
            QObject::connect(removeBtn, &QPushButton::clicked, this, [cb = std::move(onRemove)]() { cb(); });
            row->addWidget(removeBtn, 0, Qt::AlignVCenter);
        }
    }

protected:
    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton && m_onSelect) {
            m_onSelect();
            event->accept();
            return;
        }
        QFrame::mousePressEvent(event);
    }

private:
    std::function<void()> m_onSelect;
};

class HexDropFilter final : public QObject
{
public:
    explicit HexDropFilter(std::function<void(const QString &)> onHexDropped, QObject *parent = nullptr)
        : QObject(parent)
        , m_onHexDropped(std::move(onHexDropped))
    {
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (event->type() == QEvent::DragEnter) {
            auto *drag = static_cast<QDragEnterEvent *>(event);
            if (drag->mimeData() && drag->mimeData()->hasUrls()) {
                for (const QUrl &url : drag->mimeData()->urls()) {
                    if (url.isLocalFile() && url.toLocalFile().endsWith(QStringLiteral(".hex"), Qt::CaseInsensitive)) {
                        drag->acceptProposedAction();
                        return true;
                    }
                }
            }
        } else if (event->type() == QEvent::Drop) {
            auto *drop = static_cast<QDropEvent *>(event);
            if (drop->mimeData() && drop->mimeData()->hasUrls()) {
                for (const QUrl &url : drop->mimeData()->urls()) {
                    if (url.isLocalFile() && url.toLocalFile().endsWith(QStringLiteral(".hex"), Qt::CaseInsensitive)) {
                        if (m_onHexDropped)
                            m_onHexDropped(url.toLocalFile());
                        drop->acceptProposedAction();
                        return true;
                    }
                }
            }
        }
        return QObject::eventFilter(watched, event);
    }

private:
    std::function<void(const QString &)> m_onHexDropped;
};

QFrame *makeDivider(QWidget *parent)
{
    auto *line = new QFrame(parent);
    line->setObjectName(QStringLiteral("firmwareDivider"));
    line->setFrameShape(QFrame::NoFrame);
    return line;
}

QWidget *makeMetaCell(const QString &labelText, QLabel **valueOut, QWidget *parent)
{
    auto *cell = new QWidget(parent);
    cell->setStyleSheet(QStringLiteral("background: transparent;"));
    auto *box = new QVBoxLayout(cell);
    box->setContentsMargins(0, 8, 0, 8);
    box->setSpacing(3);

    auto *label = new QLabel(labelText, cell);
    label->setObjectName(QStringLiteral("firmwareFieldLabel"));
    auto *value = new QLabel(QStringLiteral("—"), cell);
    value->setObjectName(QStringLiteral("firmwareFieldValue"));
    box->addWidget(label);
    box->addWidget(value);
    if (valueOut)
        *valueOut = value;
    return cell;
}

bool stageBuiltInFirmware(QString *destinationOut, QString *errorOut)
{
    QFile embeddedFirmware(QString::fromUtf8(EmbeddedFirmwarePath));
    if (!embeddedFirmware.exists() || !embeddedFirmware.open(QIODevice::ReadOnly)) {
        if (errorOut)
            *errorOut = QStringLiteral("内置固件资源缺失。");
        return false;
    }
    const QByteArray firmwareData = embeddedFirmware.readAll();
    embeddedFirmware.close();

    QString cacheRoot = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    if (cacheRoot.isEmpty())
        cacheRoot = QDir::currentPath();

    QDir cacheDir(cacheRoot);
    if (!cacheDir.exists(QStringLiteral("firmwares")) && !cacheDir.mkpath(QStringLiteral("firmwares"))) {
        if (errorOut)
            *errorOut = QStringLiteral("无法创建固件缓存目录。");
        return false;
    }

    const QString destination = cacheDir.filePath(QStringLiteral("firmwares/") + QString::fromUtf8(CachedFirmwareName));
    QFile oldFirmware(destination);
    if (oldFirmware.exists()) {
        oldFirmware.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner |
                                   QFileDevice::ReadUser | QFileDevice::WriteUser);
        oldFirmware.remove();
    }

    QSaveFile firmwareFile(destination);
    if (!firmwareFile.open(QIODevice::WriteOnly) ||
        firmwareFile.write(firmwareData) != firmwareData.size() ||
        !firmwareFile.commit()) {
        if (errorOut)
            *errorOut = QStringLiteral("写入固件缓存失败。");
        return false;
    }

    if (destinationOut)
        *destinationOut = destination;
    return true;
}

QString localizeUpdaterStatus(const QString &status)
{
    if (status.startsWith(QStringLiteral("Entering bootloader"), Qt::CaseInsensitive))
        return QStringLiteral("正在进入 Bootloader（USB 重连属正常现象）");
    if (status.startsWith(QStringLiteral("Waiting for bootloader"), Qt::CaseInsensitive))
        return QStringLiteral("等待 Bootloader 连接…");
    if (status.startsWith(QStringLiteral("Erasing"), Qt::CaseInsensitive))
        return QStringLiteral("正在擦除旧固件…");
    if (status.startsWith(QStringLiteral("Uploading"), Qt::CaseInsensitive))
        return QStringLiteral("正在写入固件…");
    if (status.startsWith(QStringLiteral("Verifying"), Qt::CaseInsensitive))
        return QStringLiteral("正在校验固件…");
    if (status.startsWith(QStringLiteral("Rebooting"), Qt::CaseInsensitive))
        return QStringLiteral("正在重启设备…");
    if (status.startsWith(QStringLiteral("Reconnecting"), Qt::CaseInsensitive))
        return QStringLiteral("等待设备重连…");
    if (status.startsWith(QStringLiteral("Upload done"), Qt::CaseInsensitive))
        return QStringLiteral("刷写完成");
    return status;
}

} // namespace

QWidget *MainWindow::createFirmwarePanel()
{
    auto *panel = new QWidget(m_workArea);
    m_firmwarePanel = panel;
    panel->setObjectName(QStringLiteral("firmwarePanel"));
    auto *root = new QVBoxLayout(panel);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    auto *scroll = new QScrollArea(panel);
    scroll->setObjectName(QStringLiteral("firmwareScroll"));
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

    auto *body = new QWidget(scroll);
    auto *center = new QHBoxLayout(body);
    center->setContentsMargins(16, 12, 16, 18);

    auto *content = new QWidget(body);
    content->setMaximumWidth(880);
    center->addStretch();
    center->addWidget(content, 1);
    center->addStretch();

    auto *layout = new QVBoxLayout(content);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(18);

    // ------------------------------------------------------------------
    // Section 1: Firmware selection
    // ------------------------------------------------------------------
    auto *selectSection = new QVBoxLayout;
    selectSection->setSpacing(7);

    auto *selectHeader = new QHBoxLayout;
    selectHeader->setContentsMargins(0, 0, 0, 0);
    selectHeader->setSpacing(4);
    auto *selectTitle = new QLabel(QStringLiteral("固件"), content);
    selectTitle->setObjectName(QStringLiteral("firmwareSectionTitle"));
    selectHeader->addWidget(selectTitle);
    selectHeader->addStretch(1);

    auto makeHeaderIconBtn = [content](FirmwareGlyph glyph, const QString &tip) {
        auto *btn = new QPushButton(content);
        btn->setObjectName(QStringLiteral("firmwareIconAction"));
        btn->setFixedSize(30, 30);
        btn->setCursor(Qt::PointingHandCursor);
        btn->setFocusPolicy(Qt::NoFocus);
        btn->setIcon(QIcon(new FirmwareGlyphEngine(glyph, false)));
        btn->setIconSize(QSize(17, 17));
        btn->setToolTip(tip);
        return btn;
    };

    m_firmwareImportButton = makeHeaderIconBtn(FirmwareGlyph::ImportHex, QStringLiteral("导入 .hex"));
    m_firmwareDownloadLatestButton = makeHeaderIconBtn(FirmwareGlyph::Reload, QStringLiteral("重载内置固件"));
    connect(m_firmwareImportButton, &QPushButton::clicked, this, &MainWindow::importLocalFirmware);
    connect(m_firmwareDownloadLatestButton, &QPushButton::clicked, this, &MainWindow::importLatestFirmware);
    selectHeader->addWidget(m_firmwareImportButton);
    selectHeader->addWidget(m_firmwareDownloadLatestButton);
    selectSection->addLayout(selectHeader);

    auto *selectCard = new QFrame(content);
    selectCard->setObjectName(QStringLiteral("firmwareCard"));
    selectCard->setAcceptDrops(true);
    auto *selectCardLayout = new QVBoxLayout(selectCard);
    selectCardLayout->setContentsMargins(8, 8, 8, 8);
    selectCardLayout->setSpacing(4);

    m_firmwareItemsContainer = new QWidget(selectCard);
    m_firmwareItemsContainer->setStyleSheet(QStringLiteral("background: transparent;"));
    auto *itemsLayout = new QVBoxLayout(m_firmwareItemsContainer);
    itemsLayout->setContentsMargins(0, 0, 0, 0);
    itemsLayout->setSpacing(4);
    selectCardLayout->addWidget(m_firmwareItemsContainer);

    selectCard->installEventFilter(new HexDropFilter([this](const QString &path) {
        FirmwareEntry entry;
        entry.name = QFileInfo(path).fileName();
        entry.path = QDir::cleanPath(path);
        entry.builtIn = false;
        entry.valid = FirmwareUpdater::inspectHexFile(entry.path, &entry.info, &entry.error);

        auto &entries = firmwareRegistry(m_firmwarePanel);
        int existing = -1;
        for (int i = 0; i < entries.size(); ++i) {
            if (QDir::cleanPath(entries[i].path).compare(entry.path, Qt::CaseInsensitive) == 0) {
                existing = i;
                break;
            }
        }
        if (existing >= 0)
            entries[existing] = entry;
        else
            entries.append(entry);

        m_selectedFirmwarePath = entry.path;
        refreshFirmwareUiState();
    }, selectCard));

    selectSection->addWidget(selectCard);
    layout->addLayout(selectSection);

    // ------------------------------------------------------------------
    // Section 2: Image Details & Pre-check
    // ------------------------------------------------------------------
    auto *detailSection = new QVBoxLayout;
    detailSection->setSpacing(7);

    auto *detailHeader = new QHBoxLayout;
    detailHeader->setContentsMargins(0, 0, 0, 0);
    auto *detailTitle = new QLabel(QStringLiteral("镜像详情"), content);
    detailTitle->setObjectName(QStringLiteral("firmwareSectionTitle"));
    detailHeader->addWidget(detailTitle);
    detailHeader->addStretch(1);

    m_firmwareVerifyBadge = new QLabel(QStringLiteral("未加载"), content);
    m_firmwareVerifyBadge->setObjectName(QStringLiteral("firmwareVerifyBadge"));
    detailHeader->addWidget(m_firmwareVerifyBadge);
    detailSection->addLayout(detailHeader);

    auto *detailCard = new QFrame(content);
    detailCard->setObjectName(QStringLiteral("firmwareCard"));
    auto *detailLayout = new QVBoxLayout(detailCard);
    detailLayout->setContentsMargins(18, 4, 18, 4);
    detailLayout->setSpacing(0);

    auto *gridRow1 = new QHBoxLayout;
    gridRow1->setSpacing(24);
    gridRow1->addWidget(makeMetaCell(QStringLiteral("目标芯片"), &m_firmwareTargetValue, detailCard), 1);
    gridRow1->addWidget(makeMetaCell(QStringLiteral("起始地址"), &m_firmwareBaseAddrValue, detailCard), 1);
    detailLayout->addLayout(gridRow1);
    detailLayout->addWidget(makeDivider(detailCard));

    auto *gridRow2 = new QHBoxLayout;
    gridRow2->setSpacing(24);
    gridRow2->addWidget(makeMetaCell(QStringLiteral("镜像大小"), &m_firmwareSizeValue, detailCard), 1);
    gridRow2->addWidget(makeMetaCell(QStringLiteral("CRC32"), &m_firmwareCrcValue, detailCard), 1);
    detailLayout->addLayout(gridRow2);
    detailLayout->addWidget(makeDivider(detailCard));

    detailLayout->addWidget(makeMetaCell(QStringLiteral("向量表"), &m_firmwareVectorValue, detailCard));
    detailSection->addWidget(detailCard);
    layout->addLayout(detailSection);

    // ------------------------------------------------------------------
    // Section 3: Flash progress & actions
    // ------------------------------------------------------------------
    auto *flashSection = new QVBoxLayout;
    flashSection->setSpacing(7);

    auto *flashHeader = new QHBoxLayout;
    flashHeader->setContentsMargins(0, 0, 0, 0);
    auto *flashTitle = new QLabel(QStringLiteral("固件刷写"), content);
    flashTitle->setObjectName(QStringLiteral("firmwareSectionTitle"));
    flashHeader->addWidget(flashTitle);
    flashHeader->addStretch(1);

    m_firmwareDeviceBadge = new QLabel(QStringLiteral("未连接"), content);
    m_firmwareDeviceBadge->setObjectName(QStringLiteral("firmwareDeviceBadge"));
    flashHeader->addWidget(m_firmwareDeviceBadge);
    flashSection->addLayout(flashHeader);

    auto *flashCard = new QFrame(content);
    flashCard->setObjectName(QStringLiteral("firmwareCard"));
    auto *flashCardLayout = new QVBoxLayout(flashCard);
    flashCardLayout->setContentsMargins(18, 16, 18, 16);
    flashCardLayout->setSpacing(14);

    m_firmwareStepper = new FirmwareStageStepper(flashCard);
    flashCardLayout->addWidget(m_firmwareStepper);
    flashCardLayout->addWidget(makeDivider(flashCard));

    auto *actionRow = new QHBoxLayout;
    actionRow->setContentsMargins(0, 0, 0, 0);
    actionRow->setSpacing(14);

    auto *progressCol = new QVBoxLayout;
    progressCol->setContentsMargins(0, 0, 0, 0);
    progressCol->setSpacing(6);

    auto *statusHeader = new QHBoxLayout;
    statusHeader->setContentsMargins(0, 0, 0, 0);
    m_firmwareStatusLabel = new QLabel(QStringLiteral("准备就绪"), flashCard);
    m_firmwareStatusLabel->setObjectName(QStringLiteral("firmwareStatusLabel"));
    m_firmwareStatusLabel->setProperty("tone", QStringLiteral("muted"));
    m_firmwarePercentLabel = new QLabel(QStringLiteral("0%"), flashCard);
    m_firmwarePercentLabel->setObjectName(QStringLiteral("firmwarePercentLabel"));
    statusHeader->addWidget(m_firmwareStatusLabel, 1);
    statusHeader->addWidget(m_firmwarePercentLabel, 0);
    progressCol->addLayout(statusHeader);

    m_firmwareUploadProgress = new QProgressBar(flashCard);
    m_firmwareUploadProgress->setObjectName(QStringLiteral("firmwareSlimProgress"));
    m_firmwareUploadProgress->setRange(0, 100);
    m_firmwareUploadProgress->setValue(0);
    m_firmwareUploadProgress->setTextVisible(false);
    progressCol->addWidget(m_firmwareUploadProgress);

    actionRow->addLayout(progressCol, 1);

    m_firmwareUploadButton = new QPushButton(QIcon(new FirmwareGlyphEngine(FirmwareGlyph::Flash, true)),
                                             QStringLiteral(" 刷写"),
                                             flashCard);
    m_firmwareUploadButton->setObjectName(QStringLiteral("firmwareFlashBtn"));
    m_firmwareUploadButton->setCursor(Qt::PointingHandCursor);
    m_firmwareUploadButton->setFocusPolicy(Qt::NoFocus);
    m_firmwareUploadButton->setIconSize(QSize(15, 15));
    m_firmwareUploadButton->setToolTip(QStringLiteral("刷写固件"));
    connect(m_firmwareUploadButton, &QPushButton::clicked, this, &MainWindow::uploadSelectedFirmware);

    m_firmwareCancelButton = new QPushButton(flashCard);
    m_firmwareCancelButton->setObjectName(QStringLiteral("firmwareStopBtn"));
    m_firmwareCancelButton->setCursor(Qt::PointingHandCursor);
    m_firmwareCancelButton->setFocusPolicy(Qt::NoFocus);
    m_firmwareCancelButton->setIcon(QIcon(new FirmwareGlyphEngine(FirmwareGlyph::Stop, false)));
    m_firmwareCancelButton->setIconSize(QSize(15, 15));
    m_firmwareCancelButton->setToolTip(QStringLiteral("停止刷写"));
    m_firmwareCancelButton->setEnabled(false);
    connect(m_firmwareCancelButton, &QPushButton::clicked, this, &MainWindow::cancelFirmwareUpload);

    actionRow->addWidget(m_firmwareUploadButton, 0, Qt::AlignVCenter);
    actionRow->addWidget(m_firmwareCancelButton, 0, Qt::AlignVCenter);
    flashCardLayout->addLayout(actionRow);

    flashSection->addWidget(flashCard);
    layout->addLayout(flashSection);

    // ------------------------------------------------------------------
    // Restrained bottom notice
    // ------------------------------------------------------------------
    auto *notice = new QLabel(
        QStringLiteral("刷写期间请保持电机停止且勿断开 USB；若意外中断，重新上电后可再次刷写。"),
        content);
    notice->setObjectName(QStringLiteral("firmwareNoticeLabel"));
    notice->setWordWrap(true);
    layout->addWidget(notice);

    layout->addStretch(1);
    scroll->setWidget(body);
    root->addWidget(scroll);

    // Auto-stage built-in firmware so the page opens populated and verified.
    importLatestFirmware();
    return panel;
}

void MainWindow::importLatestFirmware()
{
    QString destination;
    QString stageError;
    if (!stageBuiltInFirmware(&destination, &stageError)) {
        if (m_firmwareStatusLabel) {
            m_firmwareStatusLabel->setText(stageError);
            m_firmwareStatusLabel->setProperty("tone", QStringLiteral("error"));
            repolish(m_firmwareStatusLabel);
        }
        return;
    }

    FirmwareEntry builtIn;
    builtIn.name = QString::fromUtf8(CachedFirmwareName);
    builtIn.path = QDir::cleanPath(destination);
    builtIn.builtIn = true;
    builtIn.valid = FirmwareUpdater::inspectHexFile(builtIn.path, &builtIn.info, &builtIn.error);

    auto &entries = firmwareRegistry(m_firmwarePanel);
    int existing = -1;
    for (int i = 0; i < entries.size(); ++i) {
        if (entries[i].builtIn) {
            existing = i;
            break;
        }
    }
    if (existing >= 0)
        entries[existing] = builtIn;
    else
        entries.prepend(builtIn);

    m_selectedFirmwarePath = builtIn.path;
    if (auto *stepper = static_cast<FirmwareStageStepper *>(m_firmwareStepper))
        stepper->reset();
    if (m_firmwareUploadProgress) {
        m_firmwareUploadProgress->setValue(0);
        m_firmwareUploadProgress->setProperty("tone", QString());
        repolish(m_firmwareUploadProgress);
    }
    if (m_firmwarePercentLabel)
        m_firmwarePercentLabel->setText(QStringLiteral("0%"));
    refreshFirmwareUiState();
}

void MainWindow::importLocalFirmware()
{
    if (m_firmwareUploadActive)
        return;
    const QString path = QFileDialog::getOpenFileName(
        this, QStringLiteral("导入固件 HEX"), QString(), QStringLiteral("Intel HEX (*.hex)"));
    if (path.isEmpty())
        return;

    FirmwareEntry entry;
    entry.name = QFileInfo(path).fileName();
    entry.path = QDir::cleanPath(path);
    entry.builtIn = false;
    entry.valid = FirmwareUpdater::inspectHexFile(entry.path, &entry.info, &entry.error);

    auto &entries = firmwareRegistry(m_firmwarePanel);
    int existing = -1;
    for (int i = 0; i < entries.size(); ++i) {
        if (QDir::cleanPath(entries[i].path).compare(entry.path, Qt::CaseInsensitive) == 0) {
            existing = i;
            break;
        }
    }
    if (existing >= 0)
        entries[existing] = entry;
    else
        entries.append(entry);

    m_selectedFirmwarePath = entry.path;
    if (auto *stepper = static_cast<FirmwareStageStepper *>(m_firmwareStepper))
        stepper->reset();
    if (m_firmwareUploadProgress) {
        m_firmwareUploadProgress->setValue(0);
        m_firmwareUploadProgress->setProperty("tone", QString());
        repolish(m_firmwareUploadProgress);
    }
    if (m_firmwarePercentLabel)
        m_firmwarePercentLabel->setText(QStringLiteral("0%"));
    refreshFirmwareUiState();
}

void MainWindow::refreshFirmwareUiState()
{
    if (!m_firmwareItemsContainer)
        return;

    auto &entries = firmwareRegistry(m_firmwarePanel);
    int selectedIndex = -1;
    for (int i = 0; i < entries.size(); ++i) {
        if (entries[i].path == m_selectedFirmwarePath) {
            selectedIndex = i;
            break;
        }
    }
    if (selectedIndex < 0 && !entries.isEmpty()) {
        selectedIndex = 0;
        m_selectedFirmwarePath = entries[0].path;
    }

    // Rebuild selectable firmware rows cleanly.
    auto *itemsLayout = qobject_cast<QVBoxLayout *>(m_firmwareItemsContainer->layout());
    while (QLayoutItem *child = itemsLayout->takeAt(0)) {
        if (QWidget *w = child->widget()) {
            w->hide();
            w->deleteLater();
        }
        delete child;
    }

    if (entries.isEmpty()) {
        auto *empty = new QLabel(QStringLiteral("暂无可用固件，请导入本地 .hex 或重载内置固件。"),
                                 m_firmwareItemsContainer);
        empty->setObjectName(QStringLiteral("firmwareFieldLabel"));
        empty->setContentsMargins(10, 12, 10, 12);
        itemsLayout->addWidget(empty);
    } else {
        for (int i = 0; i < entries.size(); ++i) {
            const QString rowPath = entries[i].path;
            auto *row = new FirmwareRowWidget(
                entries[i],
                i == selectedIndex,
                [this, rowPath]() {
                    if (m_firmwareUploadActive)
                        return;
                    m_selectedFirmwarePath = rowPath;
                    if (auto *stepper = static_cast<FirmwareStageStepper *>(m_firmwareStepper))
                        stepper->reset();
                    if (m_firmwareUploadProgress) {
                        m_firmwareUploadProgress->setValue(0);
                        m_firmwareUploadProgress->setProperty("tone", QString());
                        repolish(m_firmwareUploadProgress);
                    }
                    if (m_firmwarePercentLabel)
                        m_firmwarePercentLabel->setText(QStringLiteral("0%"));
                    refreshFirmwareUiState();
                },
                entries[i].builtIn ? std::function<void()>() : [this, rowPath]() {
                    if (m_firmwareUploadActive)
                        return;
                    auto &list = firmwareRegistry(m_firmwarePanel);
                    for (int k = 0; k < list.size(); ++k) {
                        if (list[k].path == rowPath) {
                            list.removeAt(k);
                            break;
                        }
                    }
                    if (m_selectedFirmwarePath == rowPath)
                        m_selectedFirmwarePath.clear();
                    refreshFirmwareUiState();
                },
                m_firmwareItemsContainer);
            itemsLayout->addWidget(row);
        }
    }

    // Update Image Details & Pre-check card.
    m_selectedFirmwareValid = false;
    if (selectedIndex >= 0) {
        const FirmwareEntry &sel = entries[selectedIndex];
        m_selectedFirmwareValid = sel.valid;
        m_firmwareTargetValue->setText(QStringLiteral("STM32G431"));
        if (sel.valid) {
            m_firmwareVerifyBadge->setText(QStringLiteral("校验通过"));
            m_firmwareVerifyBadge->setProperty("state", QStringLiteral("ok"));
            m_firmwareBaseAddrValue->setText(formatHex32(sel.info.baseAddress));
            m_firmwareSizeValue->setText(QStringLiteral("%1 / %2")
                                             .arg(formatKb(sel.info.imageBytes), formatKb(sel.info.maxImageBytes)));
            m_firmwareCrcValue->setText(formatHex32(sel.info.crc32));
            m_firmwareVectorValue->setText(QStringLiteral("MSP %1  ·  Reset %2")
                                               .arg(formatHex32(sel.info.initialSp),
                                                    formatHex32(sel.info.resetHandler)));
            m_firmwareVectorValue->setProperty("tone", QString());
        } else {
            m_firmwareVerifyBadge->setText(QStringLiteral("校验失败"));
            m_firmwareVerifyBadge->setProperty("state", QStringLiteral("error"));
            m_firmwareBaseAddrValue->setText(QStringLiteral("—"));
            m_firmwareSizeValue->setText(QStringLiteral("—"));
            m_firmwareCrcValue->setText(QStringLiteral("—"));
            m_firmwareVectorValue->setText(sel.error.isEmpty() ? QStringLiteral("镜像校验未通过。") : sel.error);
            m_firmwareVectorValue->setProperty("tone", QStringLiteral("error"));
        }
    } else {
        m_firmwareVerifyBadge->setText(QStringLiteral("未加载"));
        m_firmwareVerifyBadge->setProperty("state", QString());
        m_firmwareTargetValue->setText(QStringLiteral("—"));
        m_firmwareBaseAddrValue->setText(QStringLiteral("—"));
        m_firmwareSizeValue->setText(QStringLiteral("—"));
        m_firmwareCrcValue->setText(QStringLiteral("—"));
        m_firmwareVectorValue->setText(QStringLiteral("—"));
        m_firmwareVectorValue->setProperty("tone", QString());
    }
    repolish(m_firmwareVerifyBadge);
    repolish(m_firmwareVectorValue);

    // Update Device badge & Flash controls.
    const bool connected = !m_demo && m_serial && m_serial->isOpen();
    if (m_firmwareDeviceBadge) {
        if (connected) {
            const QString port = m_serial->portName();
            m_firmwareDeviceBadge->setText(port.isEmpty() ? QStringLiteral("已连接")
                                                          : QStringLiteral("已连接 · %1").arg(port));
            m_firmwareDeviceBadge->setProperty("state", QStringLiteral("ok"));
        } else {
            m_firmwareDeviceBadge->setText(m_demo ? tr("离线演示") : tr("未连接"));
            m_firmwareDeviceBadge->setProperty("state", QString());
        }
        repolish(m_firmwareDeviceBadge);
    }

    if (!m_firmwareUploadActive && m_firmwareStatusLabel && m_firmwareUploadProgress
        && m_firmwareUploadProgress->value() == 0) {
        if (!m_selectedFirmwareValid) {
            m_firmwareStatusLabel->setText(QStringLiteral("请先选择通过校验的固件"));
            m_firmwareStatusLabel->setProperty("tone", QStringLiteral("error"));
        } else if (!connected) {
            m_firmwareStatusLabel->setText(m_demo ? tr("演示模式已禁用刷写") : tr("请先连接设备"));
            m_firmwareStatusLabel->setProperty("tone", QStringLiteral("muted"));
        } else {
            m_firmwareStatusLabel->setText(QStringLiteral("准备就绪"));
            m_firmwareStatusLabel->setProperty("tone", QStringLiteral("muted"));
        }
        repolish(m_firmwareStatusLabel);
    }

    if (m_firmwareImportButton)
        m_firmwareImportButton->setEnabled(!m_firmwareUploadActive);
    if (m_firmwareDownloadLatestButton)
        m_firmwareDownloadLatestButton->setEnabled(!m_firmwareUploadActive);
    if (m_firmwareUploadButton)
        m_firmwareUploadButton->setEnabled(!m_firmwareUploadActive && m_selectedFirmwareValid && connected);
    if (m_firmwareCancelButton)
        m_firmwareCancelButton->setEnabled(m_firmwareUploadActive);
}

void MainWindow::onFirmwareProgressChanged(int percent, const QString &status)
{
    const int clamped = qBound(0, percent, 100);
    if (m_firmwareUploadProgress) {
        m_firmwareUploadProgress->setValue(clamped);
        m_firmwareUploadProgress->setProperty("tone", clamped >= 100 ? QStringLiteral("ok") : QString());
        repolish(m_firmwareUploadProgress);
    }
    if (m_firmwarePercentLabel)
        m_firmwarePercentLabel->setText(QStringLiteral("%1%").arg(clamped));
    if (m_firmwareStatusLabel) {
        m_firmwareStatusLabel->setText(clamped >= 100 ? QStringLiteral("刷写完成") : localizeUpdaterStatus(status));
        m_firmwareStatusLabel->setProperty("tone", clamped >= 100 ? QStringLiteral("ok") : QString());
        repolish(m_firmwareStatusLabel);
    }
    if (auto *stepper = static_cast<FirmwareStageStepper *>(m_firmwareStepper)) {
        if (clamped >= 100) {
            stepper->setStageProgress(3, true, false);
        } else if (clamped >= 96) {
            stepper->setStageProgress(3, false, false);
        } else if (clamped >= 5) {
            stepper->setStageProgress(2, false, false);
        } else if (clamped >= 1) {
            stepper->setStageProgress(1, false, false);
        } else {
            stepper->setStageProgress(0, false, false);
        }
    }
}

void MainWindow::uploadSelectedFirmware()
{
    if (m_demo) return;
    if (m_selectedFirmwarePath.isEmpty() || !m_selectedFirmwareValid) {
        StyledMessageDialog::information(this,
                                         QStringLiteral("未选择有效镜像"),
                                         QStringLiteral("请先选择通过校验的 .hex 固件后再刷写。"));
        return;
    }
    if (!m_serial || !m_serial->isOpen()) {
        StyledMessageDialog::information(this,
                                         QStringLiteral("设备未连接"),
                                         QStringLiteral("请先通过 USB 连接设备后再刷写。"));
        return;
    }

    const QString path = m_selectedFirmwarePath;
    m_firmwareUploadActive = true;
    m_expectedSerialClose = true;
    m_serialDisconnectWarningShown = false;

    if (auto *stepper = static_cast<FirmwareStageStepper *>(m_firmwareStepper))
        stepper->setStageProgress(0, false, false);
    if (m_firmwareUploadProgress) {
        m_firmwareUploadProgress->setValue(0);
        m_firmwareUploadProgress->setProperty("tone", QString());
        repolish(m_firmwareUploadProgress);
    }
    if (m_firmwarePercentLabel)
        m_firmwarePercentLabel->setText(QStringLiteral("0%"));
    if (m_firmwareStatusLabel) {
        m_firmwareStatusLabel->setText(QStringLiteral("正在校验镜像…"));
        m_firmwareStatusLabel->setProperty("tone", QString());
        repolish(m_firmwareStatusLabel);
    }
    refreshFirmwareUiState();

    QString error;
    m_device.applyDeviceStatus(0, 0);
    resetCurrentSpeedSetpoints(false);
    if (m_statusPollTimer)
        m_statusPollTimer->stop();
    if (m_connectButton)
        m_connectButton->setEnabled(false);
    m_device.setFirmwareTransferActive(true);

    if (!m_firmwareUpdater->uploadHexFile(path, &error)) {
        m_device.setFirmwareTransferActive(false);
        m_firmwareUploadActive = false;
        if (!m_serial->isOpen() || error.contains(QStringLiteral("disconnected"), Qt::CaseInsensitive)) {
            if (m_serial->isOpen())
                m_serial->close();
            m_device.applyDeviceStatus(0, 0);
            resetCurrentSpeedSetpoints(false);
            updateSerialState(false);
            refreshPorts();
        } else {
            updateSerialState(true);
            if (m_statusPollTimer)
                m_statusPollTimer->start();
        }
        QTimer::singleShot(0, this, [this]() { m_expectedSerialClose = false; });

        const QString displayErr = error.isEmpty() ? QStringLiteral("刷写失败") : error;
        if (auto *stepper = static_cast<FirmwareStageStepper *>(m_firmwareStepper))
            stepper->setStageProgress(stepper->activeOrFailedStage(), false, true);
        if (m_firmwareUploadProgress) {
            m_firmwareUploadProgress->setProperty("tone", QStringLiteral("error"));
            repolish(m_firmwareUploadProgress);
        }
        if (m_firmwareStatusLabel) {
            m_firmwareStatusLabel->setText(displayErr);
            m_firmwareStatusLabel->setProperty("tone", QStringLiteral("error"));
            repolish(m_firmwareStatusLabel);
        }
        refreshFirmwareUiState();
        StyledMessageDialog::warning(
            this,
            QStringLiteral("固件刷写失败"),
            QStringLiteral("固件更新未完成，请检查 USB 连接和固件文件后重试。"));
        return;
    }

    m_device.setFirmwareTransferActive(false);
    m_firmwareUploadActive = false;
    QTimer::singleShot(0, this, [this]() { m_expectedSerialClose = false; });

    updateSerialState(true);
    if (m_statusPollTimer)
        m_statusPollTimer->start();
    m_device.readDeviceStatus();
    onFirmwareProgressChanged(100, QStringLiteral("刷写完成"));
    refreshFirmwareUiState();
}

void MainWindow::cancelFirmwareUpload()
{
    if (m_firmwareUpdater)
        m_firmwareUpdater->cancel();
    if (m_firmwareStatusLabel) {
        m_firmwareStatusLabel->setText(QStringLiteral("正在取消…"));
        m_firmwareStatusLabel->setProperty("tone", QStringLiteral("muted"));
        repolish(m_firmwareStatusLabel);
    }
}
