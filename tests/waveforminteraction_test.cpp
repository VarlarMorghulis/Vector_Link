#include "waveforminteraction.h"

#include <cmath>

namespace {
bool closeEnough(double actual, double expected)
{
    return std::abs(actual - expected) < 1.0e-9;
}
}

int main()
{
    using namespace WaveformInteraction;

    Range range = followLatest(50.0, 5.0);
    if (!closeEnough(range.lower, 45.0) || !closeEnough(range.upper, 50.0)) {
        return 1;
    }
    range = followLatest(0.5, 1.0);
    if (!closeEnough(range.lower, 0.0) || !closeEnough(range.upper, 0.5)) {
        return 2;
    }
    range = boundTimeRange(-2.0, 3.0, 50.0);
    if (!closeEnough(range.lower, 0.0) || !closeEnough(range.upper, 5.0)) {
        return 3;
    }
    range = boundTimeRange(48.0, 53.0, 50.0);
    if (!closeEnough(range.lower, 45.0) || !closeEnough(range.upper, 50.0)) {
        return 4;
    }
    range = boundTimeRange(-5.0, 60.0, 50.0);
    if (!closeEnough(range.lower, 0.0) || !closeEnough(range.upper, 50.0)) {
        return 5;
    }

    if (needsVerticalRescale(-3.0, 3.0, -5.0, 5.0, 2.5) ||
        !needsVerticalRescale(-2.0, 2.0, -5.0, 5.0, 2.5) ||
        !needsVerticalRescale(-4.7, 4.7, -5.0, 5.0, 2.5) ||
        !needsVerticalRescale(-6.0, 3.0, -5.0, 5.0, 2.5)) {
        return 6;
    }

    range = targetVerticalRange(-3.0, 3.0, 2.5);
    if (!closeEnough(range.lower, -4.0) || !closeEnough(range.upper, 4.0)) {
        return 7;
    }
    range = targetVerticalRange(2.0, 2.0, 2.5);
    if (!closeEnough(range.lower, 1.95) || !closeEnough(range.upper, 2.05) ||
        needsVerticalRescale(2.0, 2.0, range.lower, range.upper, 2.5)) {
        return 8;
    }
    range = targetVerticalRange(0.0, 0.0, 5.0);
    if (!closeEnough(range.lower, -0.1) || !closeEnough(range.upper, 0.1) ||
        !needsVerticalRescale(0.0, 0.0, 0.0, 20.0, 5.0) ||
        needsVerticalRescale(0.0, 0.0, range.lower, range.upper, 5.0)) {
        return 9;
    }
    range = targetVerticalRange(-0.05, 0.05, 2.5);
    if (!closeEnough(range.lower, -1.0 / 15.0) ||
        !closeEnough(range.upper, 1.0 / 15.0)) {
        return 10;
    }
    range = targetVerticalRange(-48.0, -48.0, 25.0, 0.0001);
    if (!closeEnough(range.lower, -48.005) || !closeEnough(range.upper, -47.995) ||
        needsVerticalRescale(-48.0, -48.0, range.lower, range.upper, 25.0, 0.0001)) {
        return 11;
    }
    if (isVerticalRangeClipped(-3.0, 3.0, -5.0, 5.0) ||
        !isVerticalRangeClipped(0.0, 50.0, 0.0, 20.0) ||
        !isVerticalRangeClipped(-50.0, 50.0, -5.0, 55.0)) {
        return 12;
    }
    return 0;
}
