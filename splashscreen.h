#ifndef SPLASHSCREEN_H
#define SPLASHSCREEN_H

#include <QPixmap>
#include <QWidget>

class QGraphicsOpacityEffect;

class SplashScreen : public QWidget
{
    Q_OBJECT

public:
    explicit SplashScreen(QWidget *parent = nullptr);

    void start();

signals:
    void finished();

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QGraphicsOpacityEffect *m_opacityEffect = nullptr;
    QPixmap m_logo;
};

#endif // SPLASHSCREEN_H
