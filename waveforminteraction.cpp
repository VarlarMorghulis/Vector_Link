#include "waveforminteraction.h"

#include <algorithm>
#include <cmath>

namespace {
constexpr double MinimumSpan = 1.0e-6;
constexpr double TargetMajorIntervals = 4.0;
constexpr double PaddedDataSpanScale = 4.0 / 3.0;

double minimumVerticalSpan(double fallbackTick, double minimumTickScale)
{
    return std::max(MinimumSpan,
                    std::abs(fallbackTick) * std::abs(minimumTickScale) * TargetMajorIntervals);
}
}

namespace WaveformInteraction {

Range boundTimeRange(double lower, double upper, double latestTime)
{
    if (!(upper > lower)) {
        upper = lower + MinimumSpan;
    }
    if (!(latestTime > 0.0)) {
        return {lower, upper};
    }

    const double span = upper - lower;
    if (span >= latestTime) {
        return {0.0, latestTime};
    }
    if (lower < 0.0) {
        upper -= lower;
        lower = 0.0;
    }
    if (upper > latestTime) {
        lower -= upper - latestTime;
        upper = latestTime;
    }
    return {std::max(0.0, lower), std::min(latestTime, upper)};
}

Range followLatest(double latestTime, double requestedSpan)
{
    if (!(latestTime > 0.0)) {
        return {0.0, 1.0};
    }
    const double span = std::max(MinimumSpan, requestedSpan);
    if (span >= latestTime) {
        return {0.0, latestTime};
    }
    return {latestTime - span, latestTime};
}

Range targetVerticalRange(double dataLower,
                          double dataUpper,
                          double fallbackTick,
                          double minimumTickScale)
{
    if (dataUpper < dataLower) {
        std::swap(dataLower, dataUpper);
    }
    const double dataSpan = dataUpper - dataLower;
    const double targetSpan = std::max(minimumVerticalSpan(fallbackTick, minimumTickScale),
                                       dataSpan * PaddedDataSpanScale);
    const double center = (dataLower + dataUpper) * 0.5;
    return {center - targetSpan * 0.5, center + targetSpan * 0.5};
}

bool isVerticalRangeClipped(double dataLower,
                            double dataUpper,
                            double axisLower,
                            double axisUpper)
{
    if (!(axisUpper > axisLower)) {
        return true;
    }
    if (dataUpper < dataLower) {
        std::swap(dataLower, dataUpper);
    }
    return dataLower < axisLower || dataUpper > axisUpper;
}

bool needsVerticalRescale(double dataLower,
                          double dataUpper,
                          double axisLower,
                          double axisUpper,
                          double fallbackTick,
                          double minimumTickScale,
                          double minimumOccupancy,
                          double maximumOccupancy)
{
    if (isVerticalRangeClipped(dataLower, dataUpper, axisLower, axisUpper)) {
        return true;
    }

    const double dataSpan = dataUpper - dataLower;
    const double minimumAxisSpan = minimumVerticalSpan(fallbackTick, minimumTickScale);
    if (dataSpan * PaddedDataSpanScale <= minimumAxisSpan) {
        const Range target = targetVerticalRange(dataLower,
                                                 dataUpper,
                                                 fallbackTick,
                                                 minimumTickScale);
        const double axisSpan = axisUpper - axisLower;
        const double targetSpan = target.upper - target.lower;
        if (axisSpan < targetSpan * 0.9 || axisSpan > targetSpan * 1.1) {
            return true;
        }

        const double edgeMargin = axisSpan * 0.1;
        return dataLower < axisLower + edgeMargin || dataUpper > axisUpper - edgeMargin;
    }

    const double occupancy = dataSpan / (axisUpper - axisLower);
    return occupancy < minimumOccupancy || occupancy > maximumOccupancy;
}

} // namespace WaveformInteraction
