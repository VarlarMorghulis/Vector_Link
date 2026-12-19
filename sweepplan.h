#ifndef SWEEPPLAN_H
#define SWEEPPLAN_H

#include <QString>
#include <QVector>

// Pure helpers shared by the analysis page and its unit tests. Nothing here
// touches Qt widgets or the serial port, so every function is directly testable.
namespace SweepPlan {

// Geometric (log-spaced) frequency table covering [fStartHz, fEndHz] with the
// requested number of points, endpoints included.
QVector<double> logSpacedFrequencies(double fStartHz, double fEndHz, int points);

// Lock-in correlations -> Bode coordinates. These mirror the firmware math so
// the host can re-derive gain/phase from raw accumulators when needed.
double gainDbFromReIm(double re, double im, double ampRef);
double phaseDegFromReIm(double re, double im);

// Unwrap phase sequence (degrees) so consecutive points stay within +-180 deg.
QVector<double> unwrapPhasesDeg(const QVector<double> &phasesDeg);

// Convert closed-loop T(jw) to open-loop L(jw) = T(jw) / (1 - T(jw)).
bool closedToOpenLoop(const QVector<double> &freqHz,
                      const QVector<double> &closedGainDb,
                      const QVector<double> &closedPhaseDeg,
                      QVector<double> *openGainDb,
                      QVector<double> *openPhaseDeg);

// First frequency where the gain falls 3 dB below the first (low-frequency)
// point, linearly interpolated on the log10(f) axis. Returns false when the
// curve never drops that far, so callers can leave the marker hidden.
bool findMinus3dBFrequency(const QVector<double> &freqHz,
                           const QVector<double> &gainDb,
                           double *fcHz);

// Open-loop gain crossover (0 dB) and phase margin (180 + phase at crossover).
bool findPhaseMargin(const QVector<double> &freqHz,
                     const QVector<double> &openGainDb,
                     const QVector<double> &openPhaseDeg,
                     double *crossoverHz,
                     double *phaseMarginDeg);

// Open-loop -180 deg phase crossover and gain margin (-gain at -180 deg).
bool findGainMargin(const QVector<double> &freqHz,
                    const QVector<double> &openGainDb,
                    const QVector<double> &openPhaseDeg,
                    double *phaseCrossHz,
                    double *gainMarginDb);

// Bounded 3-point denoising (when enabled) followed by monotone PCHIP
// interpolation in log10(freqHz) coordinates for smooth plotting without overshoot.
void smoothAndInterpolatePchip(const QVector<double> &freqHz,
                               const QVector<double> &values,
                               bool applyBoundedDenoise,
                               double maxDeviation,
                               int segmentsPerInterval,
                               QVector<double> *outFreqHz,
                               QVector<double> *outValues);

QString csvHeader();
QString csvRow(double freqHz, double gainDb, double phaseDeg);
QString csvHeaderWithOpenLoop();
QString csvRowWithOpenLoop(double freqHz,
                           double closedGainDb,
                           double closedPhaseDeg,
                           double openGainDb,
                           double openPhaseDeg,
                           quint8 satFlags);

} // namespace SweepPlan

#endif // SWEEPPLAN_H
