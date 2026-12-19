#ifndef FIRMWAREPROGRESSBAR_H
#define FIRMWAREPROGRESSBAR_H

#include <QProgressBar>

class FirmwareProgressBar : public QProgressBar
{
    Q_OBJECT

public:
    explicit FirmwareProgressBar(QWidget *parent = nullptr);

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;
};

#endif // FIRMWAREPROGRESSBAR_H
