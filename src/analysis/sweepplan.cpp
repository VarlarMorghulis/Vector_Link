#include "sweepplan.h"

#include <QtGlobal>

#include <cmath>
#include <limits>
#include <utility>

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

QVector<double> unwrapPhasesDeg(const QVector<double> &phasesDeg)
{
    QVector<double> out = phasesDeg;
    for (int i = 1; i < out.size(); ++i) {
        double diff = out.at(i) - out.at(i - 1);
        while (diff > 180.0) {
            out[i] -= 360.0;
            diff -= 360.0;
        }
        while (diff < -180.0) {
            out[i] += 360.0;
            diff += 360.0;
        }
    }
    return out;
}

bool closedToOpenLoop(const QVector<double> &freqHz,
                      const QVector<double> &closedGainDb,
                      const QVector<double> &closedPhaseDeg,
                      QVector<double> *openGainDb,
                      QVector<double> *openPhaseDeg)
{
    const int n = freqHz.size();
    if (n == 0 || closedGainDb.size() != n || closedPhaseDeg.size() != n ||
        !openGainDb || !openPhaseDeg) {
        return false;
    }

    QVector<double> gains(n, MinusInfinityDb);
    QVector<double> phases(n, 0.0);

    for (int i = 0; i < n; ++i) {
        const double magT = std::pow(10.0, closedGainDb.at(i) / 20.0);
        const double phiRad = closedPhaseDeg.at(i) * Pi / 180.0;
        const double tr = magT * std::cos(phiRad);
        const double ti = magT * std::sin(phiRad);
        const double dr = 1.0 - tr;
        const double denomSq = qMax(dr * dr + ti * ti, 1e-8);
        const double lr = (tr * dr - ti * ti) / denomSq;
        const double li = ti / denomSq;
        const double magL = std::hypot(lr, li);
        gains[i] = (magL > 1e-15) ? (20.0 * std::log10(magL)) : MinusInfinityDb;
        phases[i] = (lr == 0.0 && li == 0.0) ? 0.0 : (std::atan2(li, lr) * 180.0 / Pi);
    }

    // Anchor unwrapping near the 0 dB gain crossover so low-frequency 1 - T -> 0
    // measurement noise cannot shift the crossover branch by +-360 degrees.
    int anchor = 0;
    double bestAbsGain = std::numeric_limits<double>::infinity();
    for (int i = 0; i < n; ++i) {
        if (gains.at(i) <= MinusInfinityDb + 1.0) {
            continue;
        }
        const double absGain = std::abs(gains.at(i));
        if (absGain < bestAbsGain) {
            bestAbsGain = absGain;
            anchor = i;
        }
    }
    if (phases.at(anchor) > 90.0 && closedPhaseDeg.at(anchor) < -60.0) {
        phases[anchor] -= 360.0;
    }

    for (int i = anchor + 1; i < n; ++i) {
        double diff = phases.at(i) - phases.at(i - 1);
        while (diff > 180.0) {
            phases[i] -= 360.0;
            diff -= 360.0;
        }
        while (diff < -180.0) {
            phases[i] += 360.0;
            diff += 360.0;
        }
    }
    for (int i = anchor - 1; i >= 0; --i) {
        double diff = phases.at(i) - phases.at(i + 1);
        while (diff > 180.0) {
            phases[i] -= 360.0;
            diff -= 360.0;
        }
        while (diff < -180.0) {
            phases[i] += 360.0;
            diff += 360.0;
        }
    }

    *openGainDb = gains;
    *openPhaseDeg = phases;
    return true;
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

bool findPhaseMargin(const QVector<double> &freqHz,
                     const QVector<double> &openGainDb,
                     const QVector<double> &openPhaseDeg,
                     double *crossoverHz,
                     double *phaseMarginDeg)
{
    const int n = freqHz.size();
    if (n < 2 || openGainDb.size() != n || openPhaseDeg.size() != n) {
        return false;
    }

    for (int i = 0; i + 1 < n; ++i) {
        const double g0 = openGainDb.at(i);
        const double g1 = openGainDb.at(i + 1);
        if (g0 < 0.0 || g1 > 0.0) {
            continue;
        }
        if (freqHz.at(i) <= 0.0 || freqHz.at(i + 1) <= 0.0) {
            continue;
        }
        const double denom = g0 - g1;
        if (denom <= 1e-12) {
            continue;
        }
        const double t = qBound(0.0, g0 / denom, 1.0);
        const double logF0 = std::log10(freqHz.at(i));
        const double logF1 = std::log10(freqHz.at(i + 1));
        const double fc = std::pow(10.0, logF0 + t * (logF1 - logF0));
        const double phaseAtCrossover = openPhaseDeg.at(i) + t * (openPhaseDeg.at(i + 1) - openPhaseDeg.at(i));
        if (crossoverHz) {
            *crossoverHz = fc;
        }
        if (phaseMarginDeg) {
            *phaseMarginDeg = 180.0 + phaseAtCrossover;
        }
        return true;
    }
    return false;
}

bool findGainMargin(const QVector<double> &freqHz,
                    const QVector<double> &openGainDb,
                    const QVector<double> &openPhaseDeg,
                    double *phaseCrossHz,
                    double *gainMarginDb)
{
    const int n = freqHz.size();
    if (n < 2 || openGainDb.size() != n || openPhaseDeg.size() != n) {
        return false;
    }

    for (int i = 0; i + 1 < n; ++i) {
        const double p0 = openPhaseDeg.at(i) + 180.0;
        const double p1 = openPhaseDeg.at(i + 1) + 180.0;
        if (p0 < 0.0 || p1 > 0.0) {
            continue;
        }
        if (freqHz.at(i) <= 0.0 || freqHz.at(i + 1) <= 0.0) {
            continue;
        }
        const double denom = p0 - p1;
        if (denom <= 1e-12) {
            continue;
        }
        const double t = qBound(0.0, p0 / denom, 1.0);
        const double logF0 = std::log10(freqHz.at(i));
        const double logF1 = std::log10(freqHz.at(i + 1));
        const double fx = std::pow(10.0, logF0 + t * (logF1 - logF0));
        const double gainAtCross = openGainDb.at(i) + t * (openGainDb.at(i + 1) - openGainDb.at(i));
        if (phaseCrossHz) {
            *phaseCrossHz = fx;
        }
        if (gainMarginDb) {
            *gainMarginDb = -gainAtCross;
        }
        return true;
    }
    return false;
}

void smoothAndInterpolatePchip(const QVector<double> &freqHz,
                               const QVector<double> &values,
                               bool applyBoundedDenoise,
                               double maxDeviation,
                               int segmentsPerInterval,
                               QVector<double> *outFreqHz,
                               QVector<double> *outValues)
{
    if (!outFreqHz || !outValues) {
        return;
    }
    outFreqHz->clear();
    outValues->clear();

    const int n = freqHz.size();
    if (n == 0 || values.size() != n) {
        return;
    }
    if (n == 1 || segmentsPerInterval <= 1) {
        *outFreqHz = freqHz;
        *outValues = values;
        return;
    }

    QVector<double> y = values;
    if (applyBoundedDenoise && n >= 3 && maxDeviation > 0.0) {
        QVector<double> filtered = y;
        for (int i = 1; i + 1 < n; ++i) {
            const double avg = 0.15 * y.at(i - 1) + 0.70 * y.at(i) + 0.15 * y.at(i + 1);
            filtered[i] = qBound(y.at(i) - maxDeviation, avg, y.at(i) + maxDeviation);
        }
        y = std::move(filtered);
    }

    QVector<double> x(n);
    for (int i = 0; i < n; ++i) {
        x[i] = std::log10(qMax(freqHz.at(i), 1e-12));
    }

    if (n == 2) {
        const int seg = segmentsPerInterval;
        outFreqHz->reserve(seg + 1);
        outValues->reserve(seg + 1);
        const double dx = x.at(1) - x.at(0);
        const double dy = y.at(1) - y.at(0);
        for (int s = 0; s < seg; ++s) {
            const double t = double(s) / seg;
            outFreqHz->append(std::pow(10.0, x.at(0) + t * dx));
            outValues->append(y.at(0) + t * dy);
        }
        outFreqHz->append(freqHz.last());
        outValues->append(y.last());
        return;
    }

    QVector<double> h(n - 1);
    QVector<double> delta(n - 1);
    for (int i = 0; i < n - 1; ++i) {
        h[i] = qMax(x.at(i + 1) - x.at(i), 1e-12);
        delta[i] = (y.at(i + 1) - y.at(i)) / h.at(i);
    }

    QVector<double> d(n, 0.0);
    for (int i = 1; i < n - 1; ++i) {
        if (delta.at(i - 1) * delta.at(i) > 0.0) {
            const double w1 = 2.0 * h.at(i) + h.at(i - 1);
            const double w2 = h.at(i) + 2.0 * h.at(i - 1);
            d[i] = (w1 + w2) / (w1 / delta.at(i - 1) + w2 / delta.at(i));
        }
    }

    auto edgeSlope = [](double h0, double h1, double d0, double d1) {
        if (d0 == 0.0) {
            return 0.0;
        }
        double slope = ((2.0 * h0 + h1) * d0 - h0 * d1) / (h0 + h1);
        if (slope * d0 <= 0.0) {
            return 0.0;
        }
        if (d0 * d1 <= 0.0 && std::abs(slope) > 3.0 * std::abs(d0)) {
            slope = 3.0 * d0;
        }
        return slope;
    };
    d[0] = edgeSlope(h.at(0), h.at(1), delta.at(0), delta.at(1));
    d[n - 1] = edgeSlope(h.at(n - 2), h.at(n - 3), delta.at(n - 2), delta.at(n - 3));

    const int seg = segmentsPerInterval;
    outFreqHz->reserve((n - 1) * seg + 1);
    outValues->reserve((n - 1) * seg + 1);

    for (int i = 0; i < n - 1; ++i) {
        const double hi = h.at(i);
        const double y0 = y.at(i);
        const double y1 = y.at(i + 1);
        const double m0 = d.at(i);
        const double m1 = d.at(i + 1);
        for (int s = 0; s < seg; ++s) {
            const double t = double(s) / seg;
            const double oneMinusT = 1.0 - t;
            const double t2 = t * t;
            const double h00 = (1.0 + 2.0 * t) * oneMinusT * oneMinusT;
            const double h10 = t * oneMinusT * oneMinusT;
            const double h01 = t2 * (3.0 - 2.0 * t);
            const double h11 = t2 * (t - 1.0);
            outFreqHz->append(std::pow(10.0, x.at(i) + t * hi));
            outValues->append(h00 * y0 + h10 * hi * m0 + h01 * y1 + h11 * hi * m1);
        }
    }
    outFreqHz->append(freqHz.last());
    outValues->append(y.last());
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

QString csvHeaderWithOpenLoop()
{
    return QStringLiteral("freq_hz,gain_db,phase_deg,open_gain_db,open_phase_deg,saturated\n");
}

QString csvRowWithOpenLoop(double freqHz,
                           double closedGainDb,
                           double closedPhaseDeg,
                           double openGainDb,
                           double openPhaseDeg,
                           quint8 satFlags)
{
    return QString::number(freqHz, 'g', 10) + QLatin1Char(',') +
           QString::number(closedGainDb, 'f', 4) + QLatin1Char(',') +
           QString::number(closedPhaseDeg, 'f', 4) + QLatin1Char(',') +
           QString::number(openGainDb, 'f', 4) + QLatin1Char(',') +
           QString::number(openPhaseDeg, 'f', 4) + QLatin1Char(',') +
           QString::number(int(satFlags)) + QLatin1Char('\n');
}

} // namespace SweepPlan
