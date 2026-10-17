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

// First frequency where the gain falls 3 dB below the first (low-frequency)
// point, linearly interpolated on the log10(f) axis. Returns false when the
// curve never drops that far, so callers can leave the marker hidden.
bool findMinus3dBFrequency(const QVector<double> &freqHz,
                           const QVector<double> &gainDb,
                           double *fcHz);

QString csvHeader();
QString csvRow(double freqHz, double gainDb, double phaseDeg);

} // namespace SweepPlan

#endif // SWEEPPLAN_H
