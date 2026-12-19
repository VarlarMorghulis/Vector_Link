#ifndef ONBOARDINGOVERLAY_H
#define ONBOARDINGOVERLAY_H

#include <QColor>
#include <QPoint>
#include <QRect>
#include <QString>
#include <QVector>
#include <QWidget>

#include <functional>

class QFrame;
class QHBoxLayout;
class QLabel;
class QPropertyAnimation;
class QPushButton;

class OnboardingOverlay final : public QWidget
{
    Q_OBJECT
    Q_PROPERTY(qreal backdropOpacity READ backdropOpacity WRITE setBackdropOpacity)

public:
    enum class Placement
    {
        Center,
        Bottom,
        Top,
        Left,
        Right,
        InsideBottom,
    };

    struct Step
    {
        QString badge;
        QString title;
        QString description;
        QString nextButtonText;
        Placement placement = Placement::Bottom;
        int spotlightPadding = 6;
        std::function<void()> onBeforeShow;
        std::function<QRect(QWidget *overlay)> targetRect;
    };

    explicit OnboardingOverlay(QWidget *parent);
    ~OnboardingOverlay() override = default;

    void setSteps(QVector<Step> steps);
    void start(int startIndex = 0);
    void finish(bool completed);

    int currentStep() const { return m_currentStep; }
    int stepCount() const { return m_steps.size(); }
    bool isTourActive() const { return m_active; }
    QRect currentSpotlightRect() const { return m_spotlightRect; }
    QRect currentCardRect() const;

    qreal backdropOpacity() const { return m_backdropOpacity; }
    void setBackdropOpacity(qreal opacity);

signals:
    void finished(bool completed);

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    enum class ArrowSide
    {
        None,
        Top,
        Bottom,
        Left,
        Right,
    };

    void showStep(int index);
    void rebuildDots();
    void updateDotStates();
    void updateGeometryAndLayout();
    void syncToParentGeometry();

    QVector<Step> m_steps;
    int m_currentStep = 0;
    bool m_active = false;
    qreal m_backdropOpacity = 1.0;

    QRect m_spotlightRect;
    bool m_hasSpotlight = false;
    ArrowSide m_arrowSide = ArrowSide::None;
    QPoint m_arrowTip;

    QFrame *m_card = nullptr;
    QLabel *m_badgeLabel = nullptr;
    QLabel *m_titleLabel = nullptr;
    QLabel *m_descLabel = nullptr;
    QPushButton *m_closeButton = nullptr;
    QPushButton *m_skipButton = nullptr;
    QPushButton *m_prevButton = nullptr;
    QPushButton *m_nextButton = nullptr;
    QWidget *m_dotsContainer = nullptr;
    QHBoxLayout *m_dotsLayout = nullptr;
    QVector<QPushButton *> m_dotButtons;
    QPropertyAnimation *m_fadeAnim = nullptr;
};

#endif // ONBOARDINGOVERLAY_H
