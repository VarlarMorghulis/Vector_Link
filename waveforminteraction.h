#ifndef WAVEFORMINTERACTION_H
#define WAVEFORMINTERACTION_H

namespace WaveformInteraction {

struct Range
{
    double lower = 0.0;
    double upper = 1.0;
};

Range boundTimeRange(double lower, double upper, double latestTime);
Range followLatest(double latestTime, double requestedSpan);
Range targetVerticalRange(double dataLower,
                          double dataUpper,
                          double fallbackTick,
                          double minimumTickScale = 0.01);
bool isVerticalRangeClipped(double dataLower,
                            double dataUpper,
                            double axisLower,
                            double axisUpper);
bool needsVerticalRescale(double dataLower,
                          double dataUpper,
                          double axisLower,
                          double axisUpper,
                          double fallbackTick,
                          double minimumTickScale = 0.01,
                          double minimumOccupancy = 0.60,
                          double maximumOccupancy = 0.90);

} // namespace WaveformInteraction

#endif // WAVEFORMINTERACTION_H
