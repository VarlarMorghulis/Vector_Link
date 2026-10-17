#pragma once

#include <QString>
#include <QVector>

namespace WaveformCsv {
struct Sample { double time; double value; };
struct Channel { QString header; QVector<Sample> samples; };
bool save(const QString &path, const QVector<Channel> &channels);
}
