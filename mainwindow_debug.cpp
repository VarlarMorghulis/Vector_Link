#include "mainwindow.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <utility>

#include <QAbstractButton>
#include <QDoubleValidator>
#include <QComboBox>
#include <QEvent>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QIcon>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QObject>
#include <QPainter>
#include <QPixmap>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QSizePolicy>
#include <QSlider>
#include <QStackedWidget>
#include <QStyle>
#include <QVBoxLayout>
#include <QWheelEvent>

namespace {
constexpr int SliderResolution = 10000;

class DebugTabWheelFilter final : public QObject
{
public:
    explicit DebugTabWheelFilter(QScrollBar *scrollBar, QObject *parent = nullptr)
        : QObject(parent)
        , m_scrollBar(scrollBar)
    {
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        Q_UNUSED(watched)
        if (event->type() != QEvent::Wheel || !m_scrollBar) {
            return false;
        }

        auto *wheel = static_cast<QWheelEvent *>(event);
        const int delta = !wheel->angleDelta().isNull() ? wheel->angleDelta().y() : wheel->pixelDelta().y();
        if (delta == 0) {
            return true;
        }

        const int direction = delta < 0 ? 1 : -1;
        m_scrollBar->setValue(m_scrollBar->value() + direction * 120);
        return true;
    }

private:
    QScrollBar *m_scrollBar = nullptr;
};

class DebugRadioDotButton final : public QAbstractButton
{
public:
    explicit DebugRadioDotButton(QWidget *parent = nullptr)
        : QAbstractButton(parent)
    {
        setCheckable(true);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::NoFocus);
        setFixedSize(18, 18);
    }

    QSize sizeHint() const override
    {
        return QSize(18, 18);
    }

protected:
    void paintEvent(QPaintEvent *event) override
    {
        Q_UNUSED(event)

        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);

        const qreal side = qMin(width(), height()) - 4.0;
        const QPointF center(width() / 2.0, height() / 2.0);
        const QRectF outer(center.x() - side / 2.0,
                           center.y() - side / 2.0,
                           side,
                           side);

        if (isChecked()) {
            painter.setPen(Qt::NoPen);
            painter.setBrush(QColor(17, 24, 39));
            painter.drawEllipse(outer);

            const qreal innerSide = side * 0.42;
            const QRectF inner(center.x() - innerSide / 2.0,
                               center.y() - innerSide / 2.0,
                               innerSide,
                               innerSide);
            painter.setBrush(Qt::white);
            painter.drawEllipse(inner);
            return;
        }

        QPen pen(QColor(17, 24, 39));
        pen.setWidthF(1.2);
        painter.setPen(pen);
        painter.setBrush(Qt::white);
        painter.drawEllipse(outer.adjusted(0.6, 0.6, -0.6, -0.6));
    }
};

struct DebugParamSpec
{
    const char *name = "";
    const char *value = "0";
    const char *unit = "";
    const char *comment = "";
    const char *syncKey = "";
    double minimum = 0.0;
    double maximum = 0.0;
    bool hasRange = false;
    int decimals = 2;
    const char *enumValues = "";
};

struct DebugModeSpec
{
    const char *title = "";
    QList<DebugParamSpec> params;
    int refIndex = -1;
    double minimum = 0.0;
    double maximum = 0.0;
    int decimals = 2;
    const char *sliderUnit = "";
};

QFrame *makeCard(QWidget *parent = nullptr)
{
    auto *card = new QFrame(parent);
    card->setObjectName("card");
    card->setFrameShape(QFrame::NoFrame);
    return card;
}

QString formatDebugValue(double value, int decimals)
{
    return QString::number(value, 'f', decimals);
}

double sliderToValue(int sliderValue, double minimum, double maximum)
{
    if (maximum <= minimum) {
        return minimum;
    }
    const double ratio = double(sliderValue) / double(SliderResolution);
    return minimum + ratio * (maximum - minimum);
}

int valueToSlider(double value, double minimum, double maximum)
{
    if (maximum <= minimum) {
        return 0;
    }
    const double clamped = std::clamp(value, minimum, maximum);
    const double ratio = (clamped - minimum) / (maximum - minimum);
    return int(std::lround(ratio * SliderResolution));
}

QPushButton *makeIconButton(QWidget *parent,
                            const QString &objectName,
                            const QString &iconPath,
                            const QSize &buttonSize,
                            const QSize &iconSize)
{
    auto *button = new QPushButton(parent);
    button->setObjectName(objectName);
    button->setCursor(Qt::PointingHandCursor);
    button->setFocusPolicy(Qt::NoFocus);
    button->setFlat(true);
    button->setFixedSize(buttonSize);
    button->setIcon(QIcon(iconPath));
    button->setIconSize(iconSize);
    return button;
}

QRect effectiveDarkBounds(const QImage &image)
{
    QRect bounds;
    for (int y = 0; y < image.height(); ++y) {
        const QRgb *line = reinterpret_cast<const QRgb *>(image.constScanLine(y));
        for (int x = 0; x < image.width(); ++x) {
            const QRgb pixel = line[x];
            if (qAlpha(pixel) < 24) {
                continue;
            }

            const int luminance = (qRed(pixel) + qGreen(pixel) + qBlue(pixel)) / 3;
            if (luminance > 96) {
                continue;
            }

            const QRect pointRect(x, y, 1, 1);
            bounds = bounds.isNull() ? pointRect : bounds.united(pointRect);
        }
    }
    return bounds;
}

QIcon makeBalancedDebugIcon(const QString &iconPath, int targetContentHeight, const QSize &canvasSize)
{
    QImage source(iconPath);
    if (source.isNull()) {
        return QIcon(iconPath);
    }

    source = source.convertToFormat(QImage::Format_ARGB32);
    const QRect bounds = effectiveDarkBounds(source);
    if (bounds.isNull()) {
        return QIcon(QPixmap::fromImage(source.scaled(canvasSize, Qt::KeepAspectRatio, Qt::SmoothTransformation)));
    }

    const QImage cropped = source.copy(bounds);
    const QImage scaled = cropped.scaledToHeight(targetContentHeight, Qt::SmoothTransformation);
    QImage canvas(canvasSize, QImage::Format_ARGB32);
    canvas.fill(Qt::transparent);

    QPainter painter(&canvas);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    const QPoint topLeft((canvas.width() - scaled.width()) / 2,
                         (canvas.height() - scaled.height()) / 2);
    painter.drawImage(topLeft, scaled);
    return QIcon(QPixmap::fromImage(canvas));
}

QIcon makeCrispDarkIcon(const QString &iconPath, int targetContentHeight, const QSize &canvasSize)
{
    QImage source(iconPath);
    if (source.isNull()) {
        return QIcon(iconPath);
    }

    source = source.convertToFormat(QImage::Format_ARGB32);
    const QRect bounds = effectiveDarkBounds(source);
    if (bounds.isNull()) {
        return QIcon(iconPath);
    }

    QImage scaled = source.copy(bounds).scaledToHeight(targetContentHeight, Qt::FastTransformation);
    scaled = scaled.convertToFormat(QImage::Format_ARGB32);
    for (int y = 0; y < scaled.height(); ++y) {
        QRgb *line = reinterpret_cast<QRgb *>(scaled.scanLine(y));
        for (int x = 0; x < scaled.width(); ++x) {
            const QRgb pixel = line[x];
            const int alpha = qAlpha(pixel);
            const int luminance = (qRed(pixel) + qGreen(pixel) + qBlue(pixel)) / 3;
            line[x] = (alpha >= 24 && luminance <= 160) ? qRgba(17, 24, 39, 255) : qRgba(0, 0, 0, 0);
        }
    }

    QImage canvas(canvasSize, QImage::Format_ARGB32);
    canvas.fill(Qt::transparent);
    QPainter painter(&canvas);
    const QPoint topLeft((canvas.width() - scaled.width()) / 2,
                         (canvas.height() - scaled.height()) / 2);
    painter.drawImage(topLeft, scaled);
    return QIcon(QPixmap::fromImage(canvas));
}

QPixmap makeDebugChoicePixmap(const QString &iconPath, int targetContentHeight, const QSize &canvasSize)
{
    QImage source(iconPath);
    if (source.isNull()) {
        return QPixmap();
    }

    constexpr int DevicePixelRatio = 4;
    const QSize rasterSize(canvasSize.width() * DevicePixelRatio,
                           canvasSize.height() * DevicePixelRatio);
    const int rasterContentHeight = targetContentHeight * DevicePixelRatio;

    source = source.convertToFormat(QImage::Format_ARGB32);
    const QRect bounds = effectiveDarkBounds(source);
    if (bounds.isNull()) {
        QPixmap pixmap = QPixmap::fromImage(source.scaled(rasterSize, Qt::KeepAspectRatio, Qt::SmoothTransformation));
        pixmap.setDevicePixelRatio(DevicePixelRatio);
        return pixmap;
    }

    const QImage scaled = source.copy(bounds).scaledToHeight(rasterContentHeight, Qt::SmoothTransformation);
    QImage canvas(rasterSize, QImage::Format_ARGB32);
    canvas.fill(Qt::transparent);

    QPainter painter(&canvas);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    painter.drawImage(QPoint((canvas.width() - scaled.width()) / 2,
                             (canvas.height() - scaled.height()) / 2),
                      scaled);
    QPixmap pixmap = QPixmap::fromImage(canvas);
    pixmap.setDevicePixelRatio(DevicePixelRatio);
    return pixmap;
}

void resizeDebugInputToText(QLineEdit *input)
{
    if (!input) {
        return;
    }

    const QString sample = input->text().isEmpty() ? QStringLiteral("0") : input->text();
    const int minimumWidth = input->fontMetrics().horizontalAdvance(QStringLiteral("0")) + 8;
    const int width = input->fontMetrics().horizontalAdvance(sample) + 8;
    input->setFixedWidth(qBound(minimumWidth, width, 150));
}

QLineEdit *makeDebugLineEdit(QWidget *parent, const QString &value, int decimals = 2)
{
    auto *input = new QLineEdit(value, parent);
    input->setObjectName("debugParamInput");
    input->setFrame(false);
    input->setFixedHeight(22);
    input->setTextMargins(0, 0, 0, 0);
    auto *validator = new QDoubleValidator(input);
    validator->setDecimals(decimals);
    validator->setNotation(QDoubleValidator::StandardNotation);
    input->setValidator(validator);
    resizeDebugInputToText(input);
    return input;
}

QWidget *makeDebugParamRow(const DebugParamSpec &spec,
                           QWidget *parent,
                           QLineEdit **inputOut,
                           const std::function<void(const QString &, QObject *, std::function<void(double)>)> &registerSync,
                           const std::function<void(const QString &, QObject *, double)> &syncValue)
{
    auto *row = new QWidget(parent);
    row->setObjectName("debugParamRow");
    row->setFixedHeight(30);

    auto *layout = new QHBoxLayout(row);
    layout->setContentsMargins(12, 0, 8, 0);
    layout->setSpacing(10);

    auto *label = new QLabel(QString::fromLatin1(spec.name), row);
    label->setObjectName("debugParamLabel");
    label->setMinimumWidth(170);
    label->setMaximumWidth(170);
    label->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Preferred);
    layout->addWidget(label, 0, Qt::AlignVCenter);

    QLineEdit *input = nullptr;
    QComboBox *combo = nullptr;
    QWidget *editorWidget = nullptr;
    QHBoxLayout *inputLayout = nullptr;
    const QString syncKey = QString::fromLatin1(spec.syncKey[0] ? spec.syncKey : spec.name);
    const QString enumValues = QString::fromLatin1(spec.enumValues);

    auto createInputFrame = [row, &editorWidget, &inputLayout]() {
        auto *inputFrame = new QWidget(row);
        inputFrame->setObjectName("debugParamInputFrame");
        inputFrame->setFixedHeight(24);
        inputFrame->setMinimumWidth(92);
        inputFrame->setMaximumWidth(360);
        inputFrame->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        inputLayout = new QHBoxLayout(inputFrame);
        inputLayout->setContentsMargins(6, 0, 6, 0);
        inputLayout->setSpacing(4);
        editorWidget = inputFrame;
    };

    if (syncKey == QStringLiteral("ramp enable")) {
        auto *choicePanel = new QWidget(row);
        choicePanel->setObjectName("debugParamChoicePanel");
        choicePanel->setFixedHeight(24);
        choicePanel->setMinimumWidth(92);
        choicePanel->setMaximumWidth(360);
        choicePanel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        auto *choiceLayout = new QHBoxLayout(choicePanel);
        choiceLayout->setContentsMargins(0, 0, 6, 0);
        choiceLayout->setSpacing(0);
        editorWidget = choicePanel;

        auto makeChoiceButton = [choicePanel](const QString &tooltip) {
            auto *button = new DebugRadioDotButton(choicePanel);
            button->setToolTip(tooltip);
            return button;
        };
        auto makeDecorIcon = [choicePanel](const QString &iconPath) {
            auto *icon = new QLabel(choicePanel);
            icon->setObjectName("debugParamChoiceIcon");
            icon->setFixedSize(20, 20);
            icon->setAlignment(Qt::AlignCenter);
            icon->setPixmap(makeDebugChoicePixmap(iconPath, 14, QSize(20, 20)));
            icon->setAttribute(Qt::WA_TransparentForMouseEvents, true);
            return icon;
        };

        auto *enableButton = makeChoiceButton(QStringLiteral("enable"));
        auto *disableButton = makeChoiceButton(QStringLiteral("disable"));
        auto *enableIcon = makeDecorIcon(QStringLiteral(":/debug_correct.png"));
        auto *disableIcon = makeDecorIcon(QStringLiteral(":/debug_wrong.png"));
        auto applyChoice = [enableButton, disableButton](double value) {
            const bool enabled = value >= 0.5;
            const QSignalBlocker blockEnable(enableButton);
            const QSignalBlocker blockDisable(disableButton);
            enableButton->setChecked(enabled);
            disableButton->setChecked(!enabled);
            enableButton->clearFocus();
            disableButton->clearFocus();
        };
        applyChoice(1.0);
        choiceLayout->addWidget(enableButton, 0, Qt::AlignVCenter);
        choiceLayout->addSpacing(6);
        choiceLayout->addWidget(enableIcon, 0, Qt::AlignVCenter);
        choiceLayout->addSpacing(64);
        choiceLayout->addWidget(disableButton, 0, Qt::AlignVCenter);
        choiceLayout->addSpacing(6);
        choiceLayout->addWidget(disableIcon, 0, Qt::AlignVCenter);
        choiceLayout->addStretch(1);

        registerSync(syncKey, row, applyChoice);
        QObject::connect(enableButton, &QAbstractButton::clicked, row, [syncKey, row, syncValue, applyChoice]() {
            applyChoice(1.0);
            syncValue(syncKey, row, 1.0);
        });
        QObject::connect(disableButton, &QAbstractButton::clicked, row, [syncKey, row, syncValue, applyChoice]() {
            applyChoice(0.0);
            syncValue(syncKey, row, 0.0);
        });
    } else if (!enumValues.isEmpty()) {
        createInputFrame();
        combo = new QComboBox(row);
        combo->setObjectName("debugParamCombo");
        combo->setFixedHeight(22);
        combo->setFocusPolicy(Qt::ClickFocus);
        const QStringList items = enumValues.split(QLatin1Char(';'), Qt::SkipEmptyParts);
        for (int index = 0; index < items.size(); ++index) {
            combo->addItem(items.at(index).trimmed(), double(index));
        }
        const int defaultIndex = qMax(0, items.indexOf(QString::fromLatin1(spec.value)));
        combo->setCurrentIndex(defaultIndex);
        inputLayout->addWidget(combo, 1, Qt::AlignVCenter);
        registerSync(syncKey, row, [combo](double value) {
            const int index = qBound(0, int(std::lround(value)), combo->count() - 1);
            const QSignalBlocker blocker(combo);
            combo->setCurrentIndex(index);
            combo->clearFocus();
        });
        QObject::connect(combo, QOverload<int>::of(&QComboBox::currentIndexChanged), row, [combo, row, syncKey, syncValue](int index) {
            if (index >= 0) {
                syncValue(syncKey, row, combo->itemData(index).toDouble());
            }
        });
    } else {
        createInputFrame();
        bool initialOk = false;
        const double initialValue = QString::fromLatin1(spec.value).toDouble(&initialOk);
        input = makeDebugLineEdit(row,
                                  initialOk ? formatDebugValue(initialValue, spec.decimals) : QString::fromLatin1(spec.value),
                                  spec.decimals);
        if (spec.hasRange) {
            auto *validator = new QDoubleValidator(spec.minimum, spec.maximum, spec.decimals, input);
            validator->setNotation(QDoubleValidator::StandardNotation);
            input->setValidator(validator);
        }
        QObject::connect(input, &QLineEdit::textChanged, input, [input]() {
            resizeDebugInputToText(input);
        });
        QObject::connect(input, &QLineEdit::editingFinished, row, [input, row, spec, syncKey, syncValue]() {
            bool ok = false;
            double value = input->text().toDouble(&ok);
            if (!ok) {
                return;
            }
            if (spec.hasRange) {
                value = qBound(spec.minimum, value, spec.maximum);
            }
            const QSignalBlocker blocker(input);
            input->setText(formatDebugValue(value, spec.decimals));
            resizeDebugInputToText(input);
            syncValue(syncKey, row, value);
        });
        inputLayout->addWidget(input, 0, Qt::AlignVCenter);

        auto *unit = new QLabel(QString::fromLatin1(spec.unit), editorWidget);
        unit->setObjectName("debugParamUnit");
        unit->setVisible(spec.unit[0] != '\0');
        inputLayout->addWidget(unit, 0, Qt::AlignVCenter);
        inputLayout->addStretch(1);
        registerSync(syncKey, row, [input, spec](double value) {
            const QSignalBlocker blocker(input);
            input->setText(formatDebugValue(value, spec.decimals));
            resizeDebugInputToText(input);
            input->clearFocus();
        });
    }
    layout->addWidget(editorWidget, 1, Qt::AlignVCenter);

    auto *upload = makeIconButton(row,
                                  QStringLiteral("debugParamUploadButton"),
                                  QStringLiteral(":/upload.png"),
                                  QSize(24, 24),
                                  QSize(20, 20));
    layout->addWidget(upload, 0, Qt::AlignVCenter);

    auto *explain = makeIconButton(row,
                                   QStringLiteral("debugParamExplainButton"),
                                   QStringLiteral(":/param_explain.png"),
                                   QSize(24, 24),
                                   QSize(20, 20));
    explain->setToolTip(QString::fromUtf8(spec.comment));
    layout->addWidget(explain, 0, Qt::AlignVCenter);

    if (inputOut) {
        *inputOut = input;
    }
    return row;
}

QLineEdit *makeRangeEdit(QWidget *parent, const QString &text)
{
    auto *input = makeDebugLineEdit(parent, text);
    input->setObjectName("debugSliderRangeInput");
    input->setFixedSize(58, 24);
    input->setAlignment(Qt::AlignCenter);
    return input;
}
}

QWidget *MainWindow::createLeftPanel()
{
    auto *panel = new QFrame(m_workArea);
    m_leftPanel = panel;
    panel->setObjectName("leftPanel");
    panel->setMinimumWidth(500);
    panel->setMaximumWidth(570);
    panel->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);

    auto *layout = new QVBoxLayout(panel);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    layout->addWidget(createControlCard(), 1);

    return panel;
}

QWidget *MainWindow::createControlCard()
{
    const QList<DebugModeSpec> modes = {
        {"Current Mode",
         {{"current ref", "0", "A", "电流设定值", "current ref", -10.0, 10.0, true, 2, ""},
          {"id kp", "0", "", "电流环d轴比例系数", "id kp", 0.0, 0.0, false, 2, ""},
          {"id ki", "0", "", "电流环d轴积分系数", "id ki", 0.0, 0.0, false, 2, ""},
          {"iq kp", "0", "", "电流环q轴比例系数", "iq kp", 0.0, 0.0, false, 2, ""},
          {"iq ki", "0", "", "电流环q轴积分系数", "iq ki", 0.0, 0.0, false, 2, ""},
          {"current bandwidth", "200", "Hz", "电流环带宽", "current bandwidth", 10.0, 500.0, true, 0, ""}},
         0,
         -10.0,
         10.0,
         2,
         "A"},
        {"Speed Mode",
         {{"speed ref", "0", "Turns/s", "速度设定值", "speed ref", -50.0, 50.0, true, 2, ""},
          {"speed kp", "0.05", "", "速度环比例系数", "speed kp", 0.01, 2.0, true, 2, ""},
          {"speed ki", "0.5", "", "速度环积分系数", "speed ki", 0.0, 2.0, true, 2, ""},
          {"ramp enable", "enable", "", "速度爬升使能", "ramp enable", 0.0, 0.0, false, 0, "enable;disable"},
          {"speed acc", "50", "Turns/s", "速度环加速度", "speed acc", 0.0, 1000.0, true, 2, ""},
          {"speed dec", "50", "Turns/s", "速度环减速度", "speed dec", 0.0, 1000.0, true, 2, ""},
          {"current output limit", "5", "A", "电流输出限制", "current output limit", 0.5, 50.0, true, 2, ""}},
         0,
         -50.0,
         50.0,
         2,
         "Turns/s"},
        {"Position Mode",
         {{"pos ref", "0", "Turns", "位置设定值", "pos ref", -10.0, 10.0, true, 2, ""},
          {"speed kp", "0.05", "", "速度环比例系数", "speed kp", 0.01, 2.0, true, 2, ""},
          {"speed ki", "0.5", "", "速度环积分系数", "speed ki", 0.0, 2.0, true, 2, ""},
          {"pos kp", "0", "", "位置环比例系数", "pos kp", 0.01, 1.0, true, 2, ""},
          {"pos kd", "0", "", "位置环微分系数", "pos kd", 0.0, 5.0, true, 2, ""},
          {"pos acc", "10", "Turns/s", "位置环加速度", "pos acc", 0.0, 200.0, true, 2, ""},
          {"pos dec", "10", "Turns/s", "位置环减速度", "pos dec", 0.0, 200.0, true, 2, ""},
          {"current output limit", "5", "A", "电流输出限制", "current output limit", 0.5, 50.0, true, 2, ""},
          {"speed output limit", "10", "Turns/s", "转速输出限制", "speed output limit", 0.0, 400.0, true, 2, ""}},
         0,
         -10.0,
         10.0,
         2,
         "Turns"},
        {"Motor Identification", {}, -1, 0.0, 0.0, 2, ""},
        {"Encoder Calibration", {}, -1, 0.0, 0.0, 2, ""},
    };

    auto *card = makeCard(m_leftPanel);
    card->setMinimumHeight(490);

    auto *root = new QVBoxLayout(card);
    root->setContentsMargins(10, 0, 10, 10);
    root->setSpacing(8);

    auto *tabBar = new QWidget(card);
    tabBar->setObjectName("debugModeTabBar");
    auto *tabBarLayout = new QHBoxLayout(tabBar);
    tabBarLayout->setContentsMargins(0, 0, 0, 0);
    tabBarLayout->setSpacing(4);

    auto *leftButton = makeIconButton(tabBar,
                                      QStringLiteral("debugModeTabScrollButton"),
                                      QStringLiteral(":/debug_left.png"),
                                      QSize(18, 16),
                                      QSize(10, 10));
    auto *rightButton = makeIconButton(tabBar,
                                       QStringLiteral("debugModeTabScrollButton"),
                                       QStringLiteral(":/debug_right.png"),
                                       QSize(18, 16),
                                       QSize(10, 10));

    auto *tabScroll = new QScrollArea(tabBar);
    tabScroll->setObjectName("debugModeTabScroll");
    tabScroll->setWidgetResizable(true);
    tabScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    tabScroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    tabScroll->setFrameShape(QFrame::NoFrame);
    tabScroll->setFixedHeight(16);

    auto *tabContent = new QWidget(tabScroll);
    auto *tabsLayout = new QHBoxLayout(tabContent);
    tabsLayout->setContentsMargins(0, 0, 0, 0);
    tabsLayout->setSpacing(4);

    QList<QPushButton *> tabButtons;
    for (int i = 0; i < modes.size(); ++i) {
        const QString title = QString::fromLatin1(modes.at(i).title);
        auto *tab = new QPushButton(title, tabContent);
        tab->setObjectName("debugModeTab");
        tab->setProperty("active", i == 0);
        tab->setToolTip(title);
        tab->setCursor(Qt::PointingHandCursor);
        tab->setFocusPolicy(Qt::NoFocus);
        tab->setFlat(true);
        QFont tabFont = tab->font();
        tabFont.setPixelSize(10);
        tab->setFont(tabFont);
        tab->setFixedHeight(16);
        tab->setIcon(makeCrispDarkIcon(QStringLiteral(":/debug_mode.png"), 9, QSize(12, 12)));
        tab->setIconSize(QSize(12, 12));
        const int tabWidth = tab->fontMetrics().horizontalAdvance(title) + 26;
        tab->setFixedWidth(qMax(78, tabWidth));
        tabButtons.append(tab);
        tabsLayout->addWidget(tab);
    }
    tabsLayout->addStretch(1);
    tabScroll->setWidget(tabContent);

    tabBarLayout->addWidget(leftButton, 0, Qt::AlignVCenter);
    tabBarLayout->addWidget(tabScroll, 1);
    tabBarLayout->addWidget(rightButton, 0, Qt::AlignVCenter);
    root->addWidget(tabBar);

    auto *tabWheelFilter = new DebugTabWheelFilter(tabScroll->horizontalScrollBar(), card);
    tabScroll->installEventFilter(tabWheelFilter);
    tabScroll->viewport()->installEventFilter(tabWheelFilter);
    tabContent->installEventFilter(tabWheelFilter);
    leftButton->installEventFilter(tabWheelFilter);
    rightButton->installEventFilter(tabWheelFilter);
    for (auto *tab : std::as_const(tabButtons)) {
        tab->installEventFilter(tabWheelFilter);
    }

    auto *pages = new QStackedWidget(card);
    pages->setObjectName("debugModePages");
    auto registerDebugSync = [this](const QString &key, QObject *owner, std::function<void(double)> writeUiValue) {
        registerParameterUiBinding(key, owner, std::move(writeUiValue));
    };
    auto syncDebugValue = [this](const QString &key, QObject *source, double value) {
        syncParameterUiValue(key, source, value);
    };
    QList<QLineEdit *> refInputs;
    for (const auto &mode : modes) {
        auto *scroll = new QScrollArea(pages);
        scroll->setObjectName("debugParamScroll");
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);

        auto *page = new QWidget(scroll);
        page->setObjectName("debugParamPage");
        auto *pageLayout = new QVBoxLayout(page);
        pageLayout->setContentsMargins(0, 0, 4, 0);
        pageLayout->setSpacing(6);

        QLineEdit *refInput = nullptr;
        for (int row = 0; row < mode.params.size(); ++row) {
            QLineEdit **targetInput = row == mode.refIndex ? &refInput : nullptr;
            pageLayout->addWidget(makeDebugParamRow(mode.params.at(row), page, targetInput, registerDebugSync, syncDebugValue));
        }
        pageLayout->addStretch(1);
        scroll->setWidget(page);
        pages->addWidget(scroll);
        refInputs.append(refInput);
    }
    auto *paramBox = new QWidget(card);
    paramBox->setObjectName("debugParamBox");
    auto *paramBoxLayout = new QVBoxLayout(paramBox);
    paramBoxLayout->setContentsMargins(1, 8, 1, 8);
    paramBoxLayout->setSpacing(8);
    paramBoxLayout->addWidget(pages, 1);

    auto *sliderPanel = new QWidget(paramBox);
    sliderPanel->setObjectName("debugSetpointPanel");
    sliderPanel->setAttribute(Qt::WA_StyledBackground, true);
    auto *sliderLayout = new QVBoxLayout(sliderPanel);
    sliderLayout->setContentsMargins(10, 0, 10, 0);
    sliderLayout->setSpacing(4);

    auto *rangeLayout = new QHBoxLayout;
    rangeLayout->setContentsMargins(0, 0, 0, 0);
    rangeLayout->setSpacing(6);
    auto *minimumInput = makeRangeEdit(sliderPanel, formatDebugValue(modes.at(0).minimum, modes.at(0).decimals));
    auto *unitLabel = new QLabel(QString::fromLatin1(modes.at(0).sliderUnit), sliderPanel);
    unitLabel->setObjectName("debugSliderUnit");
    auto *maximumInput = makeRangeEdit(sliderPanel, formatDebugValue(modes.at(0).maximum, modes.at(0).decimals));
    rangeLayout->addWidget(minimumInput, 0, Qt::AlignVCenter);
    rangeLayout->addStretch(1);
    rangeLayout->addWidget(unitLabel, 0, Qt::AlignVCenter);
    rangeLayout->addStretch(1);
    rangeLayout->addWidget(maximumInput, 0, Qt::AlignVCenter);
    sliderLayout->addLayout(rangeLayout);

    auto *slider = new QSlider(Qt::Horizontal, sliderPanel);
    slider->setObjectName("debugSetpointSlider");
    slider->setRange(0, SliderResolution);
    slider->setValue(valueToSlider(0.0, modes.at(0).minimum, modes.at(0).maximum));
    slider->setFixedHeight(34);
    sliderLayout->addWidget(slider);
    paramBoxLayout->addWidget(sliderPanel);
    root->addWidget(paramBox, 1);

    auto *runStopPanel = new QWidget(card);
    runStopPanel->setObjectName("debugRunStopPanel");
    auto *runStopLayout = new QHBoxLayout(runStopPanel);
    runStopLayout->setContentsMargins(0, 0, 0, 0);
    runStopLayout->setSpacing(34);
    runStopLayout->addStretch(1);
    auto currentModeIndex = std::make_shared<int>(0);
    auto *runButton = makeIconButton(runStopPanel,
                                     QStringLiteral("debugRunStopButton"),
                                     QStringLiteral(":/debug_run.png"),
                                     QSize(34, 34),
                                     QSize(28, 28));
    auto *stopButton = makeIconButton(runStopPanel,
                                      QStringLiteral("debugRunStopButton"),
                                      QStringLiteral(":/debug_stop.png"),
                                      QSize(34, 34),
                                      QSize(28, 28));
    runButton->setIcon(makeBalancedDebugIcon(QStringLiteral(":/debug_run.png"), 20, QSize(28, 28)));
    stopButton->setIcon(makeBalancedDebugIcon(QStringLiteral(":/debug_stop.png"), 20, QSize(28, 28)));
    runButton->setToolTip(QStringLiteral("\u542f\u52a8"));
    stopButton->setToolTip(QStringLiteral("\u505c\u6b62"));
    QObject::connect(runButton, &QPushButton::clicked, card, [this, currentModeIndex]() {
        if (!m_serial || !m_serial->isOpen()) {
            QMessageBox::warning(this, QString(), QStringLiteral("\u8bf7\u5148\u8fde\u63a5\u8bbe\u5907"));
            return;
        }
        // Future protocol hook: Motor_Disable -> current selected debug mode.
        switch (*currentModeIndex) {
        case 0:
            setTopDisplayMode(DebugDisplayMode::CurrentMode);
            break;
        case 1:
            setTopDisplayMode(DebugDisplayMode::SpeedMode);
            break;
        case 2:
            setTopDisplayMode(DebugDisplayMode::PositionMode);
            break;
        case 3:
            setTopDisplayMode(DebugDisplayMode::MotorIdentification);
            break;
        case 4:
            setTopDisplayMode(DebugDisplayMode::EncoderCalibration);
            break;
        default:
            setTopDisplayMode(DebugDisplayMode::MotorReleased);
            break;
        }
    });
    QObject::connect(stopButton, &QPushButton::clicked, card, [this]() {
        // Future protocol hook: any mode -> Motor_Disable.
        setTopDisplayMode(DebugDisplayMode::MotorReleased);
    });
    runStopLayout->addWidget(runButton, 0, Qt::AlignCenter);
    runStopLayout->addWidget(stopButton, 0, Qt::AlignCenter);
    runStopLayout->addStretch(1);
    root->addWidget(runStopPanel);

    auto syncSliderFromRef = [slider, refInputs, minimumInput, maximumInput, currentModeIndex]() {
        const int index = *currentModeIndex;
        if (index < 0 || index >= refInputs.size() || !refInputs.at(index)) {
            return;
        }

        bool valueOk = false;
        bool minOk = false;
        bool maxOk = false;
        double value = refInputs.at(index)->text().toDouble(&valueOk);
        double minimum = minimumInput->text().toDouble(&minOk);
        double maximum = maximumInput->text().toDouble(&maxOk);
        if (!valueOk || !minOk || !maxOk || maximum <= minimum) {
            return;
        }

        const QSignalBlocker blocker(slider);
        slider->setValue(valueToSlider(value, minimum, maximum));
    };

    auto syncRefFromSlider = [slider, refInputs, minimumInput, maximumInput, modes, currentModeIndex, syncDebugValue]() {
        const int index = *currentModeIndex;
        if (index < 0 || index >= refInputs.size() || index >= modes.size() || !refInputs.at(index)) {
            return;
        }

        bool minOk = false;
        bool maxOk = false;
        double minimum = minimumInput->text().toDouble(&minOk);
        double maximum = maximumInput->text().toDouble(&maxOk);
        if (!minOk || !maxOk || maximum <= minimum) {
            return;
        }

        auto *input = refInputs.at(index);
        const auto &mode = modes.at(index);
        const double value = sliderToValue(slider->value(), minimum, maximum);
        const QSignalBlocker blocker(input);
        input->setText(formatDebugValue(value, mode.decimals));
        resizeDebugInputToText(input);
        if (mode.params.at(mode.refIndex).syncKey[0] != '\0') {
            syncDebugValue(QString::fromLatin1(mode.params.at(mode.refIndex).syncKey), input, value);
        }
    };

    auto clampRefToCurrentRange = [syncSliderFromRef, syncRefFromSlider]() {
        syncSliderFromRef();
        syncRefFromSlider();
    };

    auto applyMode = [=](int index) {
        *currentModeIndex = index;
        pages->setCurrentIndex(index);

        for (int i = 0; i < tabButtons.size(); ++i) {
            tabButtons.at(i)->setProperty("active", i == index);
            tabButtons.at(i)->style()->unpolish(tabButtons.at(i));
            tabButtons.at(i)->style()->polish(tabButtons.at(i));
        }

        const bool hasSlider = index >= 0 && index < modes.size() && modes.at(index).refIndex >= 0;
        sliderPanel->setVisible(hasSlider);
        if (!hasSlider) {
            return;
        }

        minimumInput->setText(formatDebugValue(modes.at(index).minimum, modes.at(index).decimals));
        maximumInput->setText(formatDebugValue(modes.at(index).maximum, modes.at(index).decimals));
        unitLabel->setText(QString::fromLatin1(modes.at(index).sliderUnit));
        syncSliderFromRef();
        syncRefFromSlider();
    };

    for (int i = 0; i < tabButtons.size(); ++i) {
        QObject::connect(tabButtons.at(i), &QPushButton::clicked, card, [applyMode, i]() {
            applyMode(i);
        });
    }

    QObject::connect(leftButton, &QPushButton::clicked, card, [tabScroll]() {
        auto *bar = tabScroll->horizontalScrollBar();
        bar->setValue(bar->value() - 120);
    });
    QObject::connect(rightButton, &QPushButton::clicked, card, [tabScroll]() {
        auto *bar = tabScroll->horizontalScrollBar();
        bar->setValue(bar->value() + 120);
    });
    QObject::connect(slider, &QSlider::valueChanged, card, syncRefFromSlider);
    QObject::connect(minimumInput, &QLineEdit::editingFinished, card, clampRefToCurrentRange);
    QObject::connect(maximumInput, &QLineEdit::editingFinished, card, clampRefToCurrentRange);
    for (auto *input : refInputs) {
        if (input) {
            QObject::connect(input, &QLineEdit::editingFinished, card, clampRefToCurrentRange);
        }
    }

    applyMode(0);
    return card;
}

QWidget *MainWindow::createParameterTable()
{
    return makeCard();
}
