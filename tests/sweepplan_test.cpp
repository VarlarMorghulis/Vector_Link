#include "sweepplan.h"

#include <QtGlobal>
#include <QtMath>

#include <cmath>

namespace {

bool fuzzy(double actual, double expected, double tolerance = 1e-6)
{
    return std::fabs(actual - expected) < tolerance;
}

} // namespace

int main()
{
    using namespace SweepPlan;

    const QVector<double> freqs = logSpacedFrequencies(1.0, 1000.0, 30);
    if (freqs.size() != 30 ||
        !fuzzy(freqs.first(), 1.0) ||
        !fuzzy(freqs.last(), 1000.0)) {
        return 1;
    }
    const double expectedRatio = std::pow(1000.0, 1.0 / 29.0);
    for (int i = 0; i + 1 < freqs.size(); ++i) {
        if (!fuzzy(freqs.at(i + 1) / freqs.at(i), expectedRatio, 1e-9)) {
            return 2;
        }
    }
    if (logSpacedFrequencies(0.0, 100.0, 10).size() != 0 ||
        logSpacedFrequencies(10.0, 100.0, 1).size() != 1 ||
        logSpacedFrequencies(100.0, 10.0, 5).first() != 10.0) {
        return 3;
    }

    // fb = M*sin(theta + phi) => Re = M*sin(phi), Im = M*cos(phi).
    const double amp = 1.0;
    const double mag = 0.5;
    const double phiDeg = 30.0;
    const double phiRad = phiDeg * M_PI / 180.0;
    const double re = mag * std::sin(phiRad);
    const double im = mag * std::cos(phiRad);
    if (!fuzzy(phaseDegFromReIm(re, im), phiDeg, 1e-9)) {
        return 4;
    }
    if (!fuzzy(gainDbFromReIm(re, im, amp), 20.0 * std::log10(0.5), 1e-9)) {
        return 5;
    }
    if (!fuzzy(phaseDegFromReIm(0.0, 0.0), 0.0) ||
        gainDbFromReIm(1.0, 1.0, 0.0) > -100.0) {
        return 6;
    }

    const QVector<double> f = {1.0, 10.0, 100.0, 1000.0};
    const QVector<double> g = {0.0, -0.5, -3.5, -20.0};
    double fc = 0.0;
    if (!findMinus3dBFrequency(f, g, &fc)) {
        return 7;
    }
    const double expectedFc = std::pow(10.0, 1.0 + (2.5 / 3.0));
    if (!fuzzy(fc, expectedFc, 1e-6)) {
        return 8;
    }

    if (findMinus3dBFrequency({1.0, 10.0, 100.0}, {0.0, -1.0, -2.0}, &fc)) {
        return 9;
    }
    if (findMinus3dBFrequency({1.0}, {0.0}, &fc) ||
        findMinus3dBFrequency({1.0, 10.0}, {0.0}, &fc)) {
        return 10;
    }
    // Reference is the first point, not the maximum.
    if (!findMinus3dBFrequency({1.0, 10.0, 100.0}, {-10.0, -10.0, -20.0}, &fc) ||
        !fuzzy(fc, std::pow(10.0, 1.3), 1e-6)) {
        return 11;
    }

    if (csvHeader() != QStringLiteral("freq_hz,gain_db,phase_deg\n")) {
        return 12;
    }
    if (csvRow(1000.0, -3.25, 12.5) != QStringLiteral("1000,-3.2500,12.5000\n")) {
        return 13;
    }

    return 0;
}
