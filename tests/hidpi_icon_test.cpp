#include "mainwindow.h"
#include "onboardingoverlay.h"

#include <QAbstractButton>
#include <QApplication>
#include <QImage>
#include <QPixmap>
#include <QPushButton>
#include <QtGlobal>

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace {
void require(bool condition, const char *message)
{
    if (!condition) {
        std::fprintf(stderr, "FAILED: %s\n", message);
        std::exit(1);
    }
}

void checkLogicalIconSize(QAbstractButton *button, qreal dpr, bool strictMatch, const char *label)
{
    require(button != nullptr, label);
    require(!button->icon().isNull(), label);
    const QSize requested = button->iconSize();
    require(requested.isValid() && requested.width() > 0 && requested.height() > 0, label);

    const QPixmap pm = button->icon().pixmap(requested, dpr);
    require(!pm.isNull(), label);

    const QSizeF logical = pm.deviceIndependentSize();
    if (logical.width() < 1.0 || logical.height() < 1.0 ||
        logical.width() > requested.width() + 1.0 ||
        logical.height() > requested.height() + 1.0) {
        std::fprintf(stderr,
                     "Icon oversize on %s (dpr=%.2f): requested=%dx%d actual=%.2fx%.2f\n",
                     label,
                     double(dpr),
                     requested.width(),
                     requested.height(),
                     logical.width(),
                     logical.height());
        std::exit(1);
    }

    if (strictMatch &&
        (std::abs(logical.width() - requested.width()) > 1.0 ||
         std::abs(logical.height() - requested.height()) > 1.0)) {
        std::fprintf(stderr,
                     "Icon size mismatch on %s (dpr=%.2f): requested=%dx%d actual=%.2fx%.2f\n",
                     label,
                     double(dpr),
                     requested.width(),
                     requested.height(),
                     logical.width(),
                     logical.height());
        std::exit(1);
    }
}

void checkButtonIconNotClipped(QPushButton *button, qreal dpr, const char *label)
{
    const QImage img = button->grab().toImage();
    require(!img.isNull(), label);

    const int xStart = qBound(0, qRound(4.0 * dpr), img.width() - 1);
    const int xEnd = qBound(xStart, qRound(30.0 * dpr), img.width() - 1);

    // Check top and bottom padding bands just inside the 1px border (y ~ 2.5 logical px)
    const int topPadY = qBound(0, qRound(2.5 * dpr), img.height() - 1);
    const int botPadY = qBound(0, img.height() - 1 - qRound(2.5 * dpr), img.height() - 1);
    for (int y : {topPadY, botPadY}) {
        for (int x = xStart; x <= xEnd; ++x) {
            const QColor c = img.pixelColor(x, y);
            if (c.red() < 230 || c.green() < 230 || c.blue() < 230) {
                std::fprintf(stderr,
                             "Icon clipped/overflowed into padding on %s (dpr=%.2f) at (%d,%d) rgb=(%d,%d,%d)\n",
                             label,
                             double(dpr),
                             x,
                             y,
                             c.red(),
                             c.green(),
                             c.blue());
                std::exit(1);
            }
        }
    }

    // Verify the icon actually rendered dark strokes in the vertical center band
    const int midYStart = qBound(0, int(img.height() * 0.30), img.height() - 1);
    const int midYEnd = qBound(midYStart, int(img.height() * 0.70), img.height() - 1);
    bool foundDarkStroke = false;
    for (int y = midYStart; y <= midYEnd && !foundDarkStroke; ++y) {
        for (int x = xStart; x <= xEnd; ++x) {
            const QColor c = img.pixelColor(x, y);
            if (c.red() < 120 && c.green() < 120 && c.blue() < 120) {
                foundDarkStroke = true;
                break;
            }
        }
    }
    require(foundDarkStroke, label);
}
} // namespace

class HiDpiIconTest
{
public:
    static void run()
    {
        qputenv("VECTOR_LINK_INITIAL_CHECK_DELAY_MS", "600000");

        MainWindow window;
        window.preloadDeferredPages();
        window.resize(1280, 760);
        window.show();
        QApplication::processEvents();

        require(window.m_modeButtons.size() >= 5 && window.m_modeButtons.at(4) != nullptr,
                "Settings mode button missing");
        window.m_modeButtons.at(4)->click();
        QApplication::processEvents();

        const qreal dpr = window.devicePixelRatioF();

        // 1. Version Card primary action button & bottom link pill buttons
        auto *primaryBtn = window.findChild<QPushButton *>(QStringLiteral("versionPrimaryActionBtn"));
        require(primaryBtn != nullptr && primaryBtn->isVisible(), "versionPrimaryActionBtn missing/hidden");
        checkLogicalIconSize(primaryBtn, dpr, true, "versionPrimaryActionBtn");
        checkButtonIconNotClipped(primaryBtn, dpr, "versionPrimaryActionBtn");

        // Both arms and the tip must survive rasterization at each tested scale.
        const auto refresh = primaryBtn->icon().pixmap(primaryBtn->iconSize(), dpr).toImage();
        for (const QPointF point : {QPointF(14, 2.5), QPointF(14, 6), QPointF(10.5, 6)}) {
            const int x = qFloor(point.x() * dpr);
            const int y = qFloor(point.y() * dpr);
            require(refresh.valid(x, y) && qAlpha(refresh.pixel(x, y)) > 90,
                    "Refresh arrowhead is incomplete");
        }

        QList<QPushButton *> pillButtons;
        for (auto *btn : window.findChildren<QPushButton *>(QStringLiteral("versionLinkPillBtn"))) {
            pillButtons.append(btn);
        }
        require(pillButtons.size() == 3, "Expected 3 versionLinkPillBtn buttons");
        for (int i = 0; i < pillButtons.size(); ++i) {
            require(pillButtons.at(i)->isVisible(), "versionLinkPillBtn hidden");
            checkLogicalIconSize(pillButtons.at(i), dpr, true, "versionLinkPillBtn");
            checkButtonIconNotClipped(pillButtons.at(i), dpr, "versionLinkPillBtn");
        }

        // 2. Parameter Action buttons (ParamActionIconEngine)
        auto *paramPanel = window.findChild<QWidget *>(QStringLiteral("parameterActionPanel"));
        require(paramPanel != nullptr, "parameterActionPanel missing");
        const auto paramButtons = paramPanel->findChildren<QAbstractButton *>();
        require(paramButtons.size() == 3, "Expected 3 parameter action buttons");
        for (auto *btn : paramButtons) {
            checkLogicalIconSize(btn, dpr, true, "parameterActionButton");
        }

        // 3. Settings nav badge icon at current DPR
        window.updateSettingsNavBadge(true, QStringLiteral("2026.12.0"));
        checkLogicalIconSize(window.m_modeButtons.at(4), dpr, true, "settingsNavBadge");

        // 4. Every button with an icon across the entire application
        int checkedButtons = 0;
        for (auto *btn : window.findChildren<QAbstractButton *>()) {
            if (!btn->icon().isNull() && btn->iconSize().isValid()) {
                const QByteArray name = btn->objectName().isEmpty()
                                            ? QByteArray(btn->metaObject()->className())
                                            : btn->objectName().toUtf8();
                checkLogicalIconSize(btn, dpr, false, name.constData());
                ++checkedButtons;
            }
        }
        require(checkedButtons > 10, "Expected at least 10 icon buttons across MainWindow");

        // 5. Verify onboarding tour walks every step cleanly and restores the page
        window.startOnboardingTour(true);
        QApplication::processEvents();
        auto *overlay = window.findChild<OnboardingOverlay *>(QStringLiteral("onboardingOverlay"));
        require(overlay != nullptr && overlay->isTourActive() && overlay->isVisible(),
                "Onboarding overlay failed to activate");
        require(overlay->stepCount() == 11, "Expected welcome and ten onboarding steps");
        const bool aiEnabled = window.m_aiEnabled;
        const bool expanded = window.m_aiExpanded;
        auto *server = window.m_mcp;
        auto *nextBtn = overlay->findChild<QPushButton *>(QStringLiteral("onboardingNextBtn"));
        require(nextBtn != nullptr, "onboardingNextBtn missing");
        for (int step = 0; step < overlay->stepCount(); ++step) {
            QApplication::processEvents();
            const QRect cardRect = overlay->currentCardRect();
            require(cardRect.isValid() && overlay->rect().contains(cardRect),
                    "Onboarding card clipped outside overlay bounds");
            if (step > 0) {
                require(overlay->currentSpotlightRect().isValid(),
                        "Onboarding spotlight rect invalid");
            }
            if (step == 8) {
                auto *toggle = window.findChild<QAbstractButton *>("aiAccessToggle");
                require(toggle && toggle->isVisible() && window.m_aiEnabled == aiEnabled,
                        "AI tour must show access controls without changing access");
                const auto center = overlay->mapFromGlobal(toggle->mapToGlobal(toggle->rect().center()));
                require(overlay->currentSpotlightRect().contains(center) && !cardRect.contains(center),
                        "AI control must be highlighted and unobstructed");
            }
            if (step == 9) {
                auto *panel = window.m_aiPanel;
                require(panel && panel->isVisible() && window.m_currentModeIndex == 2,
                        "AI drawer missing from debug tour");
                const QRect bounds(overlay->mapFromGlobal(panel->mapToGlobal(QPoint())), panel->size());
                require(overlay->currentSpotlightRect().contains(bounds.center()) && !cardRect.intersects(bounds),
                        "AI sidebar must be highlighted without covering it");
                require(window.m_aiEnabled == aiEnabled && window.m_mcp == server && window.m_aiExpanded == expanded,
                        "Tour must not start MCP or change AI state");
            }
            nextBtn->click();
            QApplication::processEvents();
        }
        require(!overlay->isTourActive() && !overlay->isVisible(),
                "Onboarding overlay did not close after last step");
        require(window.m_currentModeIndex == 4,
                "Onboarding did not restore original Settings page");

        window.startOnboardingTour(true);
        for (int i = 0; i < 9; ++i)
            nextBtn->click();
        overlay->finish(false);
        require(window.m_aiDock->isHidden() && window.m_currentModeIndex == 4
                && window.m_aiEnabled == aiEnabled && window.m_aiExpanded == expanded && window.m_mcp == server,
                "Closing sidebar preview must restore settings and access");

        std::printf("HiDpiIconTest passed (dpr=%.2f, checkedButtons=%d).\n",
                    double(dpr),
                    checkedButtons);
    }
};

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    if (app.arguments().contains("--ai-test")) {
        extern void runAiIntegrationTest();
        runAiIntegrationTest();
        return 0;
    }
    HiDpiIconTest::run();
    return 0;
}
