#include "mainwindow.h"
#include "channelwidgets.h"
#include "styledmessagedialog.h"
#include <QDialog>
#include <QFormLayout>
#include <QGridLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSettings>
#include <QUuid>
#include <QVBoxLayout>
#include <utility>

namespace
{
constexpr auto storageKey = "wave/mathChannels";

QString fixedKey(quint16 id) { return QStringLiteral("wave/appearance/%1/").arg(id); }

QString token(const QString &name) { return name.contains(' ') ? "[" + name + "]" : name; }

QString errorText(int count)
{
    return QStringLiteral("需要 %1 路硬件通道，超过 8 路上限 %2 路。请先取消部分变量。")
        .arg(count)
        .arg(count - 8);
}

PlotChannel curve(const MathChannel &m)
{
    static const QVector<QColor> colors
        = { QColor("#252830"), QColor("#865a3d"), QColor("#694ba3"), QColor("#087e8b") };
    const auto index = QUuid(m.key.mid(5)).data1 % colors.size();
    const QColor color(m.color);
    return { m.key, m.name, color.isValid() ? color : colors.at(index), 0, m.right,
        PlotEncoderRequirement::None };
}
}

QString MainWindow::waveUnit(int axis, const PlotChannel &ch) const
{
    for (const auto &item : m_math)
        if (item.key == ch.name)
            return item.unit;
    if (axis == 0)
        return ch.rightAxis ? "V" : "A";
    return axis == 1 ? "Turns/s" : "Turns";
}

QHash<QString, quint16> MainWindow::mathVariables() const
{
    QHash<QString, quint16> result;
    for (const auto &axis : m_axes)
        for (const auto &ch : axis.channels)
            if (ch.channelId)
                result.insert(ch.name.toLower(), ch.channelId);
    return result;
}

QVector<quint16> MainWindow::availableSources() const
{
    QVector<quint16> available;
    const auto mask = m_device.waveform().encoderMask();
    for (const auto &axis : m_axes) {
        for (const auto &ch : axis.channels) {
            if (!ch.channelId)
                continue;
            if (ch.encoderRequirement == PlotEncoderRequirement::OnBoard && !(mask & 1))
                continue;
            if (ch.encoderRequirement == PlotEncoderRequirement::External && !(mask & 2))
                continue;
            available.append(ch.channelId);
        }
    }
    return available;
}

WaveSelection MainWindow::waveSelection(int limit) const
{
    WaveSelection result;
    for (const auto &axis : m_axes)
        for (int i = 0; i < axis.actions.size(); ++i)
            if (axis.actions.at(i)->isChecked())
                result.addSource(axis.channels.at(i).channelId);
    const auto available = availableSources();
    for (const auto &item : m_math)
        result.addFormula(item, available, limit);
    return result;
}

void MainWindow::loadMathChannels()
{
    QSettings settings;
    for (auto &axis : m_axes) {
        for (auto &ch : axis.channels) {
            const auto key = fixedKey(ch.channelId);
            const QColor color(settings.value(key + "color").toString());
            const QString label = settings.value(key + "label").toString().trimmed();
            if (!color.isValid() && label.isEmpty())
                continue;
            if (color.isValid())
                ch.color = color;
            if (!label.isEmpty())
                ch.label = label;
            axis.plot->updateChannelStyle(ch);
        }
    }
    const auto stored = QJsonDocument::fromJson(settings.value(storageKey).toByteArray()).array();
    const auto vars = mathVariables();
    for (const auto &value : stored) {
        const auto obj = value.toObject();
        MathChannel m;
        m.axis = obj["axis"].toInt(-1);
        m.key = obj["key"].toString();
        m.name = obj["name"].toString();
        m.unit = obj["unit"].toString();
        m.color = obj["color"].toString();
        m.expression = obj["expression"].toString();
        m.right = obj["right"].toBool();
        m.enabled = obj["enabled"].toBool();
        if (m.axis < 0 || m.axis >= m_axes.size() || !m.key.startsWith("math/") || m.name.isEmpty()
            || !m.program.compile(m.expression, vars, nullptr))
            continue;
        m_math.append(m);
        m_axes[m.axis].channels.append(curve(m));
        m_axes[m.axis].plot->addChannel(curve(m));
    }
    if (!m_math.isEmpty()) {
        const QSignalBlocker guard(m_waveChannelLimitSpin);
        m_waveChannelLimitSpin->setValue(qMax(5, int(waveSelection(8).ids.size())));
    }
}

void MainWindow::saveMathChannels()
{
    QJsonArray stored;
    for (const auto &m : std::as_const(m_math))
        stored.append(QJsonObject { { "key", m.key }, { "axis", m.axis }, { "name", m.name },
            { "unit", m.unit }, { "right", m.right }, { "color", m.color }, { "enabled", m.enabled },
            { "expression", m.expression } });
    QSettings().setValue(storageKey, QJsonDocument(stored).toJson(QJsonDocument::Compact));
}

void MainWindow::replaceMathChannel(const QString &key, const MathChannel *replacement)
{
    m_device.waveform().publishPending();
    for (int i = 0; i < m_math.size(); ++i) {
        if (m_math[i].key != key)
            continue;
        auto &axis = m_axes[m_math[i].axis];
        // A label, unit or pen change must not destroy data or resubscribe.
        if (replacement && replacement->expression == m_math[i].expression
            && replacement->right == m_math[i].right) {
            m_math[i] = *replacement;
            for (auto &ch : axis.channels) {
                if (ch.name != key)
                    continue;
                ch = curve(*replacement);
                axis.plot->updateChannelStyle(ch);
                break;
            }
            saveMathChannels();
            updateWaveLegends();
            return;
        }
        axis.plot->removeChannel(key);
        for (int j = axis.channels.size() - 1; j >= 0; --j)
            if (axis.channels[j].name == key)
                axis.channels.removeAt(j);
        m_math.removeAt(i);
        break;
    }
    if (replacement) {
        auto &axis = m_axes[replacement->axis];
        m_math.append(*replacement);
        axis.channels.append(curve(*replacement));
        axis.plot->addChannel(curve(*replacement));
    }
    {
        const QSignalBlocker guard(m_waveChannelLimitSpin);
        m_waveChannelLimitSpin->setValue(
            qMax(m_waveChannelLimitSpin->value(), int(waveSelection(8).ids.size())));
    }
    saveMathChannels();
    updateChannelAvailability();
    reconfigureWaveStreaming();
}

void MainWindow::buildMathMenu(int index)
{
    auto &axis = m_axes[index];
    if (!axis.menu)
        axis.menu = ChannelUi::menu(axis.selector, true);
    auto *menu = axis.menu;
    // The physical actions belong to the selector and are reused. Each
    // generated submenu owns its own actions and must be retired separately.
    for (auto *old : menu->findChildren<QMenu *>(QString(), Qt::FindDirectChildrenOnly))
        old->deleteLater();
    menu->clear();
    auto addRow = [menu](const PlotChannel &ch, bool visible, bool paused) {
        auto *sub = ChannelUi::menu(menu, false);
        sub->setTitle(ch.label + (paused ? QStringLiteral(" · Paused") : QString()));
        auto *row = menu->addMenu(sub);
        row->setData(ch.color);
        row->setIcon(
            WaveformUi::icon(visible ? ":/wave_visible.png" : ":/wave_hidden.png", QColor("#474a4e")));
        auto *show = sub->addAction("Show");
        show->setCheckable(true);
        show->setChecked(visible);
        return sub;
    };
    for (int i = 0; i < axis.actions.size(); ++i) {
        auto *source = axis.actions.at(i);
        auto *sub = addRow(axis.channels.at(i), source->isChecked(), false);
        auto *show = sub->actions().first();
        show->setEnabled(source->isEnabled());
        connect(show, &QAction::triggered, source, &QAction::trigger);
        connect(source, &QAction::changed, show, [source, show, sub] {
            show->setEnabled(source->isEnabled());
            show->setChecked(source->isChecked());
            sub->setIcon(source->icon());
        });
        sub->addAction("Edit", this, [this, index, i] { editFixedChannel(index, i); });
    }
    menu->addSeparator();
    for (const auto &m : std::as_const(m_math)) {
        if (m.axis != index)
            continue;
        const bool paused = m.enabled && !m_selection.active.contains(m.key);
        auto *sub = addRow(curve(m), m.enabled, paused);
        auto *toggle = sub->actions().first();
        connect(toggle, &QAction::triggered, this, [this, key = m.key](bool enabled) {
            for (auto &item : m_math) {
                if (item.key != key)
                    continue;
                item.enabled = enabled;
                const int count = waveSelection(255).ids.size();
                if (enabled && count > 8) {
                    item.enabled = false;
                    StyledMessageDialog::warning(this, QStringLiteral("通道不足"), errorText(count));
                    return;
                }
                const QSignalBlocker guard(m_waveChannelLimitSpin);
                m_waveChannelLimitSpin->setValue(qMax(count, m_waveChannelLimitSpin->value()));
                break;
            }
            saveMathChannels();
            updateChannelAvailability();
            reconfigureWaveStreaming();
        });
        sub->addAction(
            QStringLiteral("Edit"), this, [this, index, key = m.key] { editMathChannel(index, key); });
        sub->addAction(
            QStringLiteral("Delete"), this, [this, key = m.key] { replaceMathChannel(key, nullptr); });
    }
    auto *add = menu->addAction("User defined", this, [this, index] { editMathChannel(index); });
    add->setObjectName("addMathChannel");
}

void MainWindow::editFixedChannel(int index, int channel)
{
    // Work with a copy during the modal dialog. Device events may arrive meanwhile.
    const PlotChannel original = m_axes[index].channels.at(channel);
    QDialog dlg(this);
    dlg.setWindowTitle("Edit channel");
    dlg.setObjectName("mathEditor");
    ChannelUi::styleEditor(dlg);
    auto *layout = new QVBoxLayout(&dlg);
    layout->setContentsMargins(20, 18, 20, 18);
    layout->setSpacing(15);
    auto *form = new QFormLayout;
    form->setSpacing(10);
    form->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    form->addRow("Source", new QLabel(original.name + "   ·   " + waveUnit(index, original)));
    auto *name = new QLineEdit(original.label);
    name->setObjectName("channelName");
    name->setPlaceholderText(original.name);
    name->setMaxLength(32);
    form->addRow("Name", name);
    auto *color = new ChannelUi::ColorPicker(original.color);
    form->addRow("Color", color);
    layout->addLayout(form);
    auto *buttons = new QHBoxLayout;
    buttons->addStretch();
    auto *save = new QPushButton("Save");
    save->setObjectName("commitFormula");
    save->setDefault(true);
    auto *cancel = new QPushButton("Cancel");
    buttons->addWidget(save);
    buttons->addWidget(cancel);
    layout->addLayout(buttons);
    connect(save, &QPushButton::clicked, &dlg, [&] {
        const auto label = name->text().trimmed();
        for (const auto &group : std::as_const(m_axes))
            for (const auto &other : group.channels)
                if (other.channelId != original.channelId
                    && (!other.label.compare(label, Qt::CaseInsensitive)
                        || !other.name.compare(label, Qt::CaseInsensitive))) {
                    StyledMessageDialog::warning(&dlg, "Channel name", "This name is already used.");
                    return;
                }
        dlg.accept();
    });
    connect(cancel, &QPushButton::clicked, &dlg, &QDialog::reject);
    if (dlg.exec() != QDialog::Accepted)
        return;
    applyFixedStyle(index,channel,name->text(),color->color());
}

void MainWindow::applyFixedStyle(int index,int channel,const QString &label,const QColor &color)
{
    auto &axis = m_axes[index];
    auto &ch = axis.channels[channel];
    ch.label = label.trimmed();
    if (ch.label.isEmpty())
        ch.label = ch.name;
    ch.color = color;
    QSettings settings;
    const auto key = fixedKey(ch.channelId);
    settings.setValue(key + "label", ch.label);
    settings.setValue(key + "color", ch.color.name());
    axis.plot->updateChannelStyle(ch);
    updateWaveLegends();
}

void MainWindow::editMathChannel(int index, QString key)
{
    MathChannel item;
    item.axis = index;
    item.key = "math/" + QUuid::createUuid().toString(QUuid::WithoutBraces);
    for (const auto &m : std::as_const(m_math))
        if (m.key == key)
            item = m;
    QDialog dlg(this);
    dlg.setObjectName("mathEditor");
    dlg.setWindowTitle("User defined");
    ChannelUi::styleEditor(dlg);
    auto *layout = new QVBoxLayout(&dlg);
    layout->setContentsMargins(20, 18, 20, 18);
    layout->setSpacing(12);
    auto *form = new QFormLayout;
    form->setSpacing(9);
    form->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    auto *name = new QLineEdit(item.name);
    auto *unit = new QLineEdit(item.unit);
    auto *side = ChannelUi::combo("mathAxis");
    side->addItems({ "Left", "Right" });
    side->setCurrentIndex(item.right ? 1 : 0);
    name->setMaxLength(32);
    unit->setMaxLength(12);
    unit->setObjectName("mathUnit");
    name->setPlaceholderText("Current Magnitude");
    name->setObjectName("mathName");
    auto *color = new ChannelUi::ColorPicker(curve(item).color);
    auto *vars = ChannelUi::combo("mathVariable");
    vars->setPlaceholderText("Insert variable…");
    const QStringList groups = { "Current", "Speed", "Position" };
    for (int i = 0; i < m_axes.size(); ++i) {
        ChannelUi::addGroup(vars, groups[i]);
        for (const auto &ch : std::as_const(m_axes[i].channels)) {
            if (!ch.channelId)
                continue;
            const auto label = ch.label == ch.name ? ch.label : ch.label + "  (" + ch.name + ")";
            ChannelUi::addVariable(vars, label, token(ch.name), ch.color, waveUnit(i, ch));
        }
    }
    vars->setCurrentIndex(-1);
    form->addRow("Name", name);
    form->addRow("Unit", unit);
    form->addRow("Axis", side);
    form->addRow("Color", color);
    form->addRow("Variable", vars);
    layout->addLayout(form);
    layout->addWidget(new QLabel("Expression"));
    auto *expr = new QLineEdit(item.expression);
    expr->setObjectName("mathExpression");
    expr->setMaxLength(512);
    expr->setPlaceholderText("sqrt(id^2 + iq^2)");
    layout->addWidget(expr);
    connect(vars, qOverload<int>(&QComboBox::activated), expr, [=](int i) {
        expr->insert(vars->itemData(i).toString());
        vars->setCurrentIndex(-1);
        expr->setFocus();
    });
    auto *grid = new QGridLayout;
    layout->addLayout(grid);
    const QStringList ops
        = { "+", "−", "×", "÷", "^", "(", ")", ",", "sqrt", "abs", "sin", "cos", "min", "max", "pi", "Del" };
    for (int i = 0; i < ops.size(); ++i) {
        const auto op = ops[i];
        auto *btn = new QPushButton(op);
        btn->setAutoDefault(false);
        btn->setFocusPolicy(Qt::NoFocus);
        grid->addWidget(btn, i / 8, i % 8);
        connect(btn, &QPushButton::clicked, expr, [=] {
            expr->setFocus();
            if (op == "Del")
                expr->backspace();
            else if (i >= 8 && i <= 13) {
                expr->insert(op + (i >= 12 ? "(,)" : "()"));
                expr->setCursorPosition(expr->cursorPosition() - (i >= 12 ? 2 : 1));
            } else
                expr->insert(op);
        });
    }
    auto *info = new QLabel;
    info->setTextFormat(Qt::PlainText);
    info->setWordWrap(true);
    layout->addWidget(info);
    auto *buttons = new QHBoxLayout;
    buttons->addStretch();
    auto *add = new QPushButton(key.isEmpty() ? "Add" : "Save");
    add->setObjectName("commitFormula");
    add->setDefault(true);
    auto *cancel = new QPushButton("Cancel");
    buttons->addWidget(add);
    buttons->addWidget(cancel);
    layout->addLayout(buttons);
    const auto names = mathVariables();
    auto validate = [&]() {
        item.name = name->text().trimmed();
        item.unit = unit->text().trimmed();
        item.expression = expr->text();
        item.right = side->currentIndex() == 1;
        QString error;
        bool ok = item.program.compile(item.expression, names, &error);
        for (const auto &group : std::as_const(m_axes))
            for (const auto &ch : group.channels)
                if (ch.channelId && !ch.label.compare(item.name, Qt::CaseInsensitive))
                    error = QStringLiteral("名称与已有通道重复");
        if (names.contains(item.name.toLower()))
            error = QStringLiteral("名称与已有通道重复");
        for (const auto &other : std::as_const(m_math))
            if (other.key != key && other.name.compare(item.name, Qt::CaseInsensitive) == 0)
                error = QStringLiteral("名称与已有通道重复");
        auto selection = waveSelection(0);
        const auto available = availableSources();
        for (const auto &other : std::as_const(m_math))
            if (other.key != key)
                selection.addFormula(other, available, 255);
        bool paused = false;
        if (ok)
            for (auto id : item.program.inputs()) {
                selection.addSource(id);
                if (!available.contains(id))
                    paused = true;
            }
        const int count = selection.ids.size();
        if (count > 8)
            error = errorText(count);
        add->setEnabled(error.isEmpty() && !item.name.isEmpty());
        info->setText(!error.isEmpty() && !expr->text().isEmpty()
                ? error
                : QStringLiteral("Hardware channels     %1 / 8").arg(count)
                    + (paused ? QStringLiteral("    源通道不可用，等待恢复") : QString()));
        return add->isEnabled();
    };
    connect(expr, &QLineEdit::textChanged, &dlg, validate);
    connect(name, &QLineEdit::textChanged, &dlg, validate);
    connect(cancel, &QPushButton::clicked, &dlg, &QDialog::reject);
    connect(add, &QPushButton::clicked, &dlg, [&] {
        if (validate())
            dlg.accept();
    });
    validate();
    if (dlg.exec() == QDialog::Accepted) {
        item.color = color->color().name();
        replaceMathChannel(key, &item);
    }
}
