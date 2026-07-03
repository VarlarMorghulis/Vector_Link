#include "mainwindow.h"

#include <QAbstractItemView>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QVBoxLayout>

namespace {
QFrame *makeCard()
{
    auto *card = new QFrame;
    card->setObjectName("card");
    card->setFrameShape(QFrame::NoFrame);
    return card;
}
}
QWidget *MainWindow::createLeftPanel()
{
    auto *panel = new QFrame;
    panel->setObjectName("leftPanel");
    panel->setMinimumWidth(360);
    panel->setMaximumWidth(430);

    auto *layout = new QVBoxLayout(panel);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(10);

    layout->addWidget(createControlCard());
    layout->addWidget(createParameterTable(), 1);

    return panel;
}

QWidget *MainWindow::createControlCard()
{
    auto *card = makeCard();
    auto *layout = new QGridLayout(card);
    layout->setContentsMargins(12, 12, 12, 12);
    layout->setHorizontalSpacing(8);
    layout->setVerticalSpacing(8);

    auto *title = new QLabel("控制");
    title->setObjectName("sectionTitle");
    layout->addWidget(title, 0, 0, 1, 3);

    layout->addWidget(makeButton("使能", true), 1, 0);
    layout->addWidget(makeButton("停止"), 1, 1);
    layout->addWidget(makeButton("清零"), 1, 2);

    const QStringList labels = {"模式", "电流", "速度", "位置"};
    const QStringList values = {"电流环", "+0.00 A", "0 rpm", "0.00 rad"};
    for (int i = 0; i < labels.size(); ++i) {
        auto *name = new QLabel(labels.at(i));
        name->setObjectName("muted");
        auto *value = new QLabel(values.at(i));
        value->setObjectName("cellValue");
        layout->addWidget(name, i + 2, 0);
        layout->addWidget(value, i + 2, 1, 1, 2);
    }

    return card;
}

QWidget *MainWindow::createParameterTable()
{
    auto *card = makeCard();
    auto *layout = new QVBoxLayout(card);
    layout->setContentsMargins(12, 12, 12, 12);
    layout->setSpacing(8);

    auto *header = new QHBoxLayout;
    auto *title = new QLabel("参数");
    title->setObjectName("sectionTitle");
    header->addWidget(title);
    header->addStretch();
    header->addWidget(makeButton("读取"));
    header->addWidget(makeButton("写入", true));
    layout->addLayout(header);

    auto *table = new QTableWidget(6, 3);
    table->setHorizontalHeaderLabels({"名称", "值", "单位"});
    table->verticalHeader()->hide();
    table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setAlternatingRowColors(true);

    const QList<QStringList> rows = {
        {"i_lim", "30.0", "A"},
        {"spd_lim", "3000", "rpm"},
        {"spd_kp", "0.020", ""},
        {"spd_ki", "0.004", ""},
        {"pos_kp", "0.80", ""},
        {"can_id", "3", ""},
    };

    for (int r = 0; r < rows.size(); ++r) {
        for (int c = 0; c < rows.at(r).size(); ++c) {
            table->setItem(r, c, new QTableWidgetItem(rows.at(r).at(c)));
        }
    }

    layout->addWidget(table, 1);
    return card;
}
