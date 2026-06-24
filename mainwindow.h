#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include "plotwidget.h"

#include <QAction>
#include <QComboBox>
#include <QLabel>
#include <QMainWindow>
#include <QMenu>
#include <QPushButton>
#include <QSerialPort>
#include <QToolButton>

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;

private slots:
    void refreshPorts();
    void toggleSerial();
    void handleSerialError(QSerialPort::SerialPortError error);
    void updateChannelAvailability();

private:
    struct AxisUi
    {
        AxisPlotWidget *plot = nullptr;
        QToolButton *selector = nullptr;
        QMenu *menu = nullptr;
        QList<QAction *> actions;
        QList<PlotChannel> channels;
    };

    QSerialPort *m_serial = nullptr;
    QComboBox *m_portCombo = nullptr;
    QPushButton *m_connectButton = nullptr;
    QLabel *m_statusLabel = nullptr;
    QLabel *m_totalChannelsLabel = nullptr;
    QList<QPushButton *> m_modeButtons;
    QList<AxisUi> m_axes;

    QWidget *createRail();
    QWidget *createLeftPanel();
    QWidget *createPlotPanel();
    QWidget *createControlCard();
    QWidget *createParameterTable();
    QWidget *createSerialPanel();
    QPushButton *makeModeButton(const QString &text, bool active = false);
    QPushButton *makeButton(const QString &text, bool primary = false);
    AxisUi createAxis(const QString &title,
                      const QString &unit,
                      const QList<PlotChannel> &channels,
                      const QStringList &defaults);

    int enabledChannelCount() const;
    void styleApp();
    void updateSerialState(bool connected);
};
#endif // MAINWINDOW_H
