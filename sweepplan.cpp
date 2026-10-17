#include "sweepplan.h"

#include <QtGlobal>

#include <cmath>

namespace SweepPlan {

namespace {
constexpr double Pi = 3.14159265358979323846;
constexpr double MinusInfinityDb = -300.0;
}

QVector<double> logSpacedFrequencies(double fStartHz, double fEndHz, int points)
{
    QVector<double> freqs;

    if (fStartHz <= 0.0 || fEndHz <= 0.0) {
        return freqs;
    }
    if (points <= 1) {
        freqs.append(fStartHz);
        return freqs;
    }

    const double start = qMin(fStartHz, fEndHz);
    const double end = qMax(fStartHz, fEndHz);
    const double ratio = std::pow(end / start, 1.0 / double(points - 1));

    freqs.reserve(points);
    double f = start;
    for (int i = 0; i < points; ++i) {
        freqs.append(f);
        f *= ratio;
    }

    // Pin the endpoints so repeated multiplication cannot drift off fEnd.
    freqs[0] = start;
    freqs[points - 1] = end;
    return freqs;
}

double gainDbFromReIm(double re, double im, double ampRef)
{
    if (ampRef <= 0.0) {
        return MinusInfinityDb;
    }

    const double magnitude = std::sqrt(re * re + im * im);
    if (magnitude <= 0.0) {
        return MinusInfinityDb;
    }

    return 20.0 * std::log10(magnitude / ampRef);
}

double phaseDegFromReIm(double re, double im)
{
    if (re == 0.0 && im == 0.0) {
        return 0.0;
    }
    return std::atan2(re, im) * 180.0 / Pi;
}

bool findMinus3dBFrequency(const QVector<double> &freqHz,
                           const QVector<double> &gainDb,
                           double *fcHz)
{
    if (freqHz.size() < 2 || freqHz.size() != gainDb.size()) {
        return false;
    }

    const double target = gainDb.first() - 3.0;

    for (int i = 0; i + 1 < gainDb.size(); ++i) {
        const double g0 = gainDb.at(i) - target;
        const double g1 = gainDb.at(i + 1) - target;
        if (g0 < 0.0 || g1 > 0.0) {
            continue;
        }
        if (freqHz.at(i) <= 0.0 || freqHz.at(i + 1) <= 0.0) {
            continue;
        }

        const double denom = g0 - g1;
        const double t = denom > 1e-12 ? g0 / denom : 0.0;
        const double logF0 = std::log10(freqHz.at(i));
        const double logF1 = std::log10(freqHz.at(i + 1));
        if (fcHz) {
            *fcHz = std::pow(10.0, logF0 + t * (logF1 - logF0));
        }
        return true;
    }

    return false;
}

QString csvHeader()
{
    return QStringLiteral("freq_hz,gain_db,phase_deg\n");
}

QString csvRow(double freqHz, double gainDb, double phaseDeg)
{
    return QString::number(freqHz, 'g', 10) + QLatin1Char(',') +
           QString::number(gainDb, 'f', 4) + QLatin1Char(',') +
           QString::number(phaseDeg, 'f', 4) + QLatin1Char('\n');
}

} // namespace SweepPlan
