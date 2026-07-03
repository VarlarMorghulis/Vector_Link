#include "mainwindow.h"

#include <QAction>
#include <QColor>
#include <QGridLayout>
#include <QMenu>
#include <QToolButton>
#include <QVBoxLayout>

namespace {
constexpr int MaxWaveChannels = 5;
}
QWidget *MainWindow::createPlotPanel()
{
    auto *panel = new QWidget;
    auto *layout = new QVBoxLayout(panel);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(8);

    m_axes.append(createAxis("CURRENT",
                             "",
                             {{"ia", "ia", QColor("#2563eb")},
                              {"ib", "ib", QColor("#16a34a")},
                              {"ic", "ic", QColor("#f97316")},
                              {"id", "id", QColor("#7c3aed")},
                              {"iq", "iq", QColor("#dc2626")},
                              {"i_set", "i_set", QColor("#0891b2")}},
                             {"ia", "ib", "ic"}));
    m_axes.append(createAxis("SPEED",
                             "",
                             {{"speed1", "speed1", QColor("#2563eb")},
                              {"speed2", "speed2", QColor("#16a34a")},
                              {"speed_set", "speed_set", QColor("#dc2626")}},
                             {"speed1"}));
    m_axes.append(createAxis("POS",
                             "",
                             {{"pos1", "pos1", QColor("#7c3aed")},
                              {"pos2", "pos2", QColor("#f97316")},
                              {"pos_set", "pos_set", QColor("#0891b2")}},
                             {"pos1"}));

    for (auto &axis : m_axes) {
        auto *wrap = new QWidget;
        auto *stack = new QGridLayout(wrap);
        stack->setContentsMargins(0, 0, 0, 0);
        stack->setSpacing(0);
        stack->addWidget(axis.plot, 0, 0);

        auto *overlay = new QWidget;
        overlay->setAttribute(Qt::WA_TransparentForMouseEvents, false);
        overlay->setStyleSheet("background: transparent;");
        auto *overlayLayout = new QVBoxLayout(overlay);
        overlayLayout->setContentsMargins(8, 3, 0, 0);
        overlayLayout->setSpacing(0);
        overlayLayout->addWidget(axis.selector, 0, Qt::AlignLeft | Qt::AlignTop);
        overlayLayout->addStretch();
        stack->addWidget(overlay, 0, 0);
        overlay->raise();

        axis.wrap = wrap;
        layout->addWidget(wrap, 1);
    }

    return panel;
}

MainWindow::AxisUi MainWindow::createAxis(const QString &title,
                                          const QString &unit,
                                          const QList<PlotChannel> &channels,
                                          const QStringList &defaults)
{
    AxisUi axis;
    axis.channels = channels;
    axis.plot = new AxisPlotWidget;
    axis.plot->setAxisInfo(title, unit);
    axis.plot->setAvailableChannels(channels);
    axis.plot->setEnabledChannels(defaults);

    axis.selector = new QToolButton;
    axis.selector->setPopupMode(QToolButton::InstantPopup);
    axis.selector->setToolButtonStyle(Qt::ToolButtonTextOnly);
    axis.selector->setObjectName("axisSelector");
    axis.selector->setCursor(Qt::PointingHandCursor);
    axis.selector->setMinimumSize(48, 24);
    axis.selector->setMaximumSize(54, 24);

    axis.menu = new QMenu(axis.selector);
    axis.menu->setStyleSheet(R"(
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
    )");
    for (const auto &channel : channels) {
        auto *action = axis.menu->addAction(channel.label);
        action->setCheckable(true);
        action->setChecked(defaults.contains(channel.name));
        action->setData(channel.name);
        axis.actions.append(action);

        connect(action, &QAction::toggled, this, [this, menu = axis.menu, plot = axis.plot](bool checked) {
            if (checked && enabledChannelCount() > MaxWaveChannels) {
                auto *action = qobject_cast<QAction *>(sender());
                if (action) {
                    action->blockSignals(true);
                    action->setChecked(false);
                    action->blockSignals(false);
                }
                return;
            }

            QStringList enabled;
            for (auto *item : menu->actions()) {
                if (item->isChecked()) {
                    enabled.append(item->data().toString());
                }
            }
            plot->setEnabledChannels(enabled);
            updateChannelAvailability();
        });
    }
    axis.selector->setMenu(axis.menu);

    return axis;
}

int MainWindow::enabledChannelCount() const
{
    int count = 0;
    for (const auto &axis : m_axes) {
        for (auto *action : axis.actions) {
            if (action->isChecked()) {
                ++count;
            }
        }
    }
    return count;
}

void MainWindow::updateChannelAvailability()
{
    const int total = enabledChannelCount();
    for (const auto &axis : m_axes) {
        int axisCount = 0;
        for (auto *action : axis.actions) {
            if (action->isChecked()) {
                ++axisCount;
            }
            action->setEnabled(action->isChecked() || total < MaxWaveChannels);
        }

        if (axis.selector && axis.plot) {
            axis.selector->setText(QString("%1/%2")
                                       .arg(axisCount)
                                       .arg(axis.actions.size()));
        }
    }
}
