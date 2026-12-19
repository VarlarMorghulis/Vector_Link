#include "channelwidgets.h"

#include <QApplication>
#include <QColorDialog>
#include <QComboBox>
#include <QDialog>
#include <QHBoxLayout>
#include <QListView>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QScrollBar>
#include <QScreen>
#include <QWheelEvent>
#include <QStandardItemModel>
#include <QStyledItemDelegate>
#include <QToolButton>

namespace ChannelUi
{
namespace
{
    constexpr int ColorRole = Qt::UserRole + 1;
    constexpr int UnitRole = Qt::UserRole + 2;
    constexpr int GroupRole = Qt::UserRole + 3;

    void checkMark(QPainter &p, const QPoint &center, const QColor &color)
    {
        p.save();
        p.translate(center);
        p.setPen(QPen(color, 1.65, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPolyline(QPolygonF { { -4, 0 }, { -1, 3 }, { 5, -3.5 } });
        p.restore();
    }

    void dot(QPainter &p, const QPoint &center, const QColor &color)
    {
        p.setBrush(color);
        p.setPen(QColor(0, 0, 0, 28));
        p.drawEllipse(center, 4, 4);
    }

    // Keep QMenu's keyboard navigation, popup placement and submenus. Draw only
    // the surface and rows so the desktop theme cannot substitute native arrows.
    class ChannelMenu final : public QMenu
    {
    public:
        ChannelMenu(QWidget *owner, bool root)
            : QMenu(owner)
        {
            setAttribute(Qt::WA_TranslucentBackground);
            setMinimumWidth(root ? 212 : 138);
            setStyleSheet("QMenu{background:transparent;border:none;padding:6px;}"
                          "QMenu::item{padding:8px 40px 8px 44px;background:transparent;}"
                          "QMenu::separator{height:9px;}");
        }

    protected:
        void paintEvent(QPaintEvent *) override
        {
            QPainter p(this);
            p.setRenderHint(QPainter::Antialiasing);
            p.setPen(QColor("#dedfe1"));
            p.setBrush(Qt::white);
            p.drawRoundedRect(QRectF(rect()).adjusted(.5, .5, -.5, -.5), 11, 11);
            for (auto *action : actions()) {
                const QRect r = actionGeometry(action);
                if (r.isEmpty())
                    continue;
                const int y = r.center().y();
                if (action->isSeparator()) {
                    p.setPen(QColor("#ececef"));
                    p.drawLine(r.left() + 8, y, r.right() - 8, y);
                    continue;
                }
                if (activeAction() == action && action->isEnabled()) {
                    p.setPen(Qt::NoPen);
                    p.setBrush(QColor("#f1f2f3"));
                    p.drawRoundedRect(r.adjusted(0, 1, 0, -1), 7, 7);
                }
                const bool channel = action->menu();
                const bool add = action->objectName() == "addMathChannel";
                auto *show = channel ? action->menu()->actions().value(0) : nullptr;
                const bool available = show ? show->isEnabled() : action->isEnabled();
                QColor ink(39, 40, 43);
                if (!available)
                    ink = QColor("#989ca3");
                const QPoint origin(r.left() + 17, y);
                if (channel) {
                    const auto icon = action->icon();
                    icon.paint(&p, QRect(origin.x() - 8, y - 8, 16, 16), Qt::AlignCenter,
                        available ? QIcon::Normal : QIcon::Disabled);
                    dot(p, QPoint(r.left() + 38, y), action->data().value<QColor>());
                    p.save();
                    p.translate(r.right() - 15, y);
                    p.setPen(QPen(QColor("#81858b"), 1.45, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
                    p.drawPolyline(QPolygonF { { -2, -4 }, { 2, 0 }, { -2, 4 } });
                    p.restore();
                } else if (add) {
                    p.setPen(QPen(ink, 1.5, Qt::SolidLine, Qt::RoundCap));
                    p.drawLine(origin - QPoint(5, 0), origin + QPoint(5, 0));
                    p.drawLine(origin - QPoint(0, 5), origin + QPoint(0, 5));
                } else if (action->isChecked()) {
                    checkMark(p, origin, ink);
                } else if (action->text() == "Edit") {
                    p.save();
                    p.translate(origin);
                    p.rotate(-45);
                    p.setPen(QPen(QColor("#686c73"), 1.35, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
                    p.setBrush(Qt::NoBrush);
                    p.drawPolygon(QPolygonF { { -7, 0 }, { -4, -2 }, { 6, -2 }, { 6, 2 }, { -4, 2 } });
                    p.drawLine(3, -2, 3, 2);
                    p.restore();
                } else if (action->text() == "Delete") {
                    p.save();
                    p.translate(origin);
                    p.setPen(QPen(QColor("#686c73"), 1.35, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
                    p.setBrush(Qt::NoBrush);
                    p.drawRoundedRect(QRectF(-4, -4, 8, 10), 1.5, 1.5);
                    p.drawLine(-6, -4, 6, -4);
                    p.drawLine(-2, -6, 2, -6);
                    p.restore();
                }
                p.setPen(ink);
                const auto textRect = r.adjusted(channel ? 52 : 34, 0, channel ? -29 : -10, 0);
                p.drawText(textRect, Qt::AlignVCenter | Qt::AlignLeft,
                    fontMetrics().elidedText(action->text(), Qt::ElideRight, textRect.width()));
            }
        }

        void mouseReleaseEvent(QMouseEvent *event) override
        {
            // The eye remains a one-click shortcut even when the row has a submenu.
            auto *row = actionAt(event->pos());
            if (event->button() == Qt::LeftButton && row && row->menu()
                && event->pos().x() < actionGeometry(row).left() + 31) {
                auto *show = row->menu()->actions().value(0);
                if (show && show->isEnabled()) {
                    close();
                    show->trigger();
                }
                event->accept();
                return;
            }
            QMenu::mouseReleaseEvent(event);
        }
    };

    class ChoiceDelegate final : public QStyledItemDelegate
    {
    public:
        explicit ChoiceDelegate(QComboBox *box) : QStyledItemDelegate(box), m_box(box) {}

        QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &idx) const override
        {
            const int padding = idx.data(ColorRole).isValid()
                ? 58 + option.fontMetrics.horizontalAdvance(idx.data(UnitRole).toString()) : 48;
            return { option.fontMetrics.horizontalAdvance(idx.data().toString()) + padding,
                idx.data(GroupRole).toBool() ? 28 : 32 };
        }

        void paint(QPainter *p, const QStyleOptionViewItem &o, const QModelIndex &idx) const override
        {
            p->save();
            p->setRenderHint(QPainter::Antialiasing);
            const auto r = o.rect.adjusted(2, 1, -2, -1);
            if (idx.data(GroupRole).toBool()) {
                auto f = o.font;
                f.setPixelSize(11);
                f.setWeight(QFont::DemiBold);
                p->setFont(f);
                p->setPen(QColor("#777b81"));
                p->drawText(r.adjusted(10, 0, 0, 0), Qt::AlignLeft | Qt::AlignVCenter, idx.data().toString());
            } else {
                if (o.state & (QStyle::State_Selected | QStyle::State_MouseOver)) {
                    p->setPen(Qt::NoPen);
                    p->setBrush(QColor("#f1f2f3"));
                    p->drawRoundedRect(r, 6, 6);
                }
                const auto color = idx.data(ColorRole).value<QColor>();
                const auto unit = idx.data(UnitRole).toString();
                if (color.isValid())
                    dot(*p, QPoint(r.left() + 16, r.center().y()), color);
                else if (idx.row() == m_box->currentIndex())
                    checkMark(*p, QPoint(r.right() - 15, r.center().y()), QColor("#383a3e"));
                const auto area = color.isValid()
                    ? r.adjusted(32, 0, -22 - o.fontMetrics.horizontalAdvance(unit), 0)
                    : r.adjusted(10, 0, -30, 0);
                p->setPen(QColor((o.state & QStyle::State_Enabled) ? "#222427" : "#9a9ea5"));
                p->drawText(area, Qt::AlignLeft | Qt::AlignVCenter,
                    o.fontMetrics.elidedText(idx.data().toString(), Qt::ElideRight, area.width()));
                p->setPen(QColor("#777b81"));
                p->drawText(r.adjusted(0, 0, -11, 0), Qt::AlignRight | Qt::AlignVCenter, unit);
            }
            p->restore();
        }

    private:
        const QComboBox *m_box;
    };

    class ChoiceBox final : public QComboBox
    {
    public:
        ChoiceBox(const QString &name, QWidget *parent) : QComboBox(parent)
        {
            setObjectName(name);
            setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
            auto *list = new QListView;
            list->setMouseTracking(true);
            list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
            list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
            list->setFrameShape(QFrame::NoFrame);
            list->viewport()->setAutoFillBackground(false);
            list->setStyleSheet(
                "QListView{background:transparent;border:none;padding:6px;outline:0;}"
                "QListView::viewport{background:transparent;}"
                "QScrollBar:vertical{background:transparent;width:7px;margin:4px 0;}"
                "QScrollBar::handle:vertical{background:#c9cbce;min-height:28px;border-radius:3px;}"
                "QScrollBar::add-line:vertical,QScrollBar::sub-line:vertical{height:0;border:none;}"
                "QScrollBar::add-page:vertical,QScrollBar::sub-page:vertical{background:transparent;}");
            setView(list);
            list->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
            setItemDelegate(new ChoiceDelegate(this));
            setMaxVisibleItems(10);
            setCursor(Qt::PointingHandCursor);
        }

        void wheelEvent(QWheelEvent *event) override
        {
            if ((objectName() == "aiPanelPermission" || objectName() == "settingsPermission") && !view()->isVisible()) {
                event->ignore();
                return;
            }
            QComboBox::wheelEvent(event);
        }

        bool eventFilter(QObject *watched, QEvent *event) override
        {
            auto *popup = view()->window();
            if (watched != popup)
                return QComboBox::eventFilter(watched, event);

            if (event->type() == QEvent::Paint) {
                QPainter p(popup);
                p.setRenderHint(QPainter::Antialiasing, true);
                p.setCompositionMode(QPainter::CompositionMode_Source);
                p.fillRect(popup->rect(), Qt::transparent);
                p.setCompositionMode(QPainter::CompositionMode_SourceOver);
                const QRectF r = QRectF(popup->rect()).adjusted(0.5, 0.5, -0.5, -0.5);
                p.setPen(QPen(QColor(QStringLiteral("#dedfe1")), 1.0));
                p.setBrush(Qt::white);
                p.drawRoundedRect(r, 10.0, 10.0);
                return true;
            }

            if (event->type() == QEvent::Show) {
                if (objectName() == "aiPanelPermission") {
                    const auto anchor = mapToGlobal(QPoint());
                    const auto bounds = screen()->availableGeometry();
                    const int x = qBound(
                        bounds.left(), anchor.x() - 6, qMax(bounds.left(), bounds.right() - popup->width() + 1));
                    popup->move(x, qMax(bounds.top(), anchor.y() - popup->height() - 6));
                } else if (objectName() == "settingsPermission") {
                    const auto anchor = mapToGlobal(QPoint());
                    const auto bounds = screen()->availableGeometry();
                    const int x = qBound(
                        bounds.left(), anchor.x(), qMax(bounds.left(), bounds.right() - popup->width() + 1));
                    int y = anchor.y() + height() + 4;
                    if (y + popup->height() > bounds.bottom())
                        y = qMax(bounds.top(), anchor.y() - popup->height() - 4);
                    popup->move(x, y);
                }
            }
            return QComboBox::eventFilter(watched, event);
        }

        void showPopup() override
        {
            auto *popup = view()->window();
            if (popup != window() && !m_popupConfigured) {
                m_popupConfigured = true;
                popup->setWindowFlags(Qt::Popup | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint);
                popup->setAttribute(Qt::WA_TranslucentBackground, true);
                popup->setAttribute(Qt::WA_NoSystemBackground, true);
                popup->setAutoFillBackground(false);
                popup->clearMask();
                popup->setObjectName("channelPopup");
                popup->setStyleSheet("QFrame#channelPopup{border:0;background:transparent;}");
                if (auto *frame = qobject_cast<QFrame *>(popup)) {
                    frame->setFrameShape(QFrame::NoFrame);
                    frame->setLineWidth(0);
                }
                popup->installEventFilter(this);
            }
            // Let narrow editors keep their layout while the popup fits the longest row.
            if (popup != window() && !view()->minimumWidth())
                popup->setMinimumWidth(qMin(screen()->availableGeometry().width(), view()->sizeHintForColumn(0) + 12));
            const bool animate = QApplication::isEffectEnabled(Qt::UI_AnimateCombo);
            if (animate)
                QApplication::setEffectEnabled(Qt::UI_AnimateCombo, false);
            QComboBox::showPopup();
            if (animate)
                QApplication::setEffectEnabled(Qt::UI_AnimateCombo, true);
            view()->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
        }

    private:
        bool m_popupConfigured = false;
    };
}

QMenu *menu(QWidget *parent, bool root) { return new ChannelMenu(parent, root); }

void styleEditor(QDialog &dialog)
{
    dialog.setMinimumWidth(414);
    dialog.setStyleSheet(
        "QDialog#mathEditor{background:white;}"
        "QDialog#mathEditor QLabel{color:#3d4045;}"
        "QDialog#mathEditor QLineEdit,QDialog#mathEditor QComboBox{background:white;border:1px solid #dcdee2;"
        "border-radius:7px;padding:0 "
        "10px;min-height:32px;selection-background-color:#dedfe2;selection-color:#222;}"
        "QDialog#mathEditor QComboBox{padding-right:28px;combobox-popup:0;}"
        "QDialog#mathEditor QComboBox::drop-down{width:26px;border:none;}"
        "QDialog#mathEditor QLineEdit:focus,QDialog#mathEditor QComboBox:focus{border:1px solid #85898e;}"
        "QDialog#mathEditor QPushButton{background:white;border:1px solid #dcdfe2;border-radius:7px;"
        "padding:6px 9px;min-height:16px;}"
        "QDialog#mathEditor QPushButton:hover{border-color:#92969a;}"
        "QDialog#mathEditor QPushButton#commitFormula{background:#202124;color:white;border-color:#202124;}"
        "QDialog#mathEditor QPushButton:disabled{color:#a4a6aa;}");
}

QComboBox *combo(const QString &name, QWidget *parent) { return new ChoiceBox(name, parent); }

void addGroup(QComboBox *box, const QString &title)
{
    box->addItem(title);
    const int row = box->count() - 1;
    box->setItemData(row, true, GroupRole);
    static_cast<QStandardItemModel *>(box->model())->item(row)->setFlags(Qt::NoItemFlags);
}

void addVariable(
    QComboBox *box, const QString &label, const QString &token, const QColor &color, const QString &unit)
{
    box->addItem(label, token);
    box->setItemData(box->count() - 1, color, ColorRole);
    box->setItemData(box->count() - 1, unit, UnitRole);
}

ColorPicker::ColorPicker(const QColor &initial)
{
    auto *row = new QHBoxLayout(this);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(6);
    for (const auto *hex :
        { "#252830", "#e23d53", "#ea7910", "#079657", "#087eab", "#3466ea", "#8451c7", "#ce419a" }) {
        auto *swatch = new QToolButton;
        swatch->setFixedSize(22, 22);
        swatch->setCursor(Qt::PointingHandCursor);
        swatch->setAutoRaise(true);
        swatch->setToolTip(hex);
        swatch->setAccessibleName(hex);
        swatch->setProperty("hex", hex);
        swatch->setAutoExclusive(true);
        swatch->setCheckable(true);
        swatch->setFocusPolicy(Qt::StrongFocus);
        row->addWidget(swatch);
        connect(swatch, &QToolButton::clicked, this, [this, hex] { select(QColor(hex)); });
    }
    m_custom = new QPushButton;
    m_custom->setObjectName("customColor");
    m_custom->setAutoDefault(false);
    m_custom->setToolTip("Custom color");
    m_custom->setCursor(Qt::PointingHandCursor);
    row->addWidget(m_custom);
    row->addStretch();
    connect(m_custom, &QPushButton::clicked, this, [this] {
        const auto color = QColorDialog::getColor(m_color, this, "Curve color");
        if (color.isValid())
            select(color);
    });
    select(initial);
}

void ColorPicker::select(const QColor &color)
{
    m_color = color;
    for (auto *btn : findChildren<QToolButton *>()) {
        const auto hex = btn->property("hex").toString();
        const bool selected = hex == color.name();
        btn->setStyleSheet(
            QStringLiteral("QToolButton{background:%1;border:3px solid white;border-radius:11px;"
                           "padding:0;} QToolButton:focus{border-color:#d4d6d9;}")
                .arg(hex));
        btn->setAutoExclusive(false);
        btn->setChecked(selected);
        btn->setAutoExclusive(true);
        if (selected)
            btn->setStyleSheet(QStringLiteral("QToolButton{background:%1;border:2px solid #303238;"
                                              "border-radius:11px;padding:0;}")
                    .arg(hex));
    }
    QPixmap chip(28, 28);
    chip.fill(Qt::transparent);
    QPainter p(&chip);
    p.setRenderHint(QPainter::Antialiasing);
    p.setBrush(color);
    p.setPen(QColor(0, 0, 0, 36));
    p.drawEllipse(QPoint(14, 14), 10, 10);
    p.end();
    m_custom->setIcon(QIcon(chip));
    m_custom->setIconSize(QSize(14, 14));
    m_custom->setText(color.name().toUpper());
}
} // namespace ChannelUi
