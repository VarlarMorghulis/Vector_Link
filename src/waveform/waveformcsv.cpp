#include "waveformcsv.h"

#include <QMap>
#include <QSaveFile>
#include <QTextStream>
#include <QLocale>
#include <cmath>

namespace WaveformCsv {
namespace {
QString escaped(QString text)
{
    text.replace(QLatin1Char('"'), QStringLiteral("\"\""));
    return QLatin1Char('"') + text + QLatin1Char('"');
}
}

bool save(const QString &path, const QVector<Channel> &channels)
{
    // Integer microseconds merge equivalent logical timestamps across channels.
    QMap<qint64, QVector<QString>> rows;
    for (int column = 0; column < channels.size(); ++column) {
        for (const Sample &sample : channels[column].samples) {
            if (!std::isfinite(sample.time) || !std::isfinite(sample.value)) continue;
            auto &row = rows[qRound64(sample.time * 1000000.0)];
            if (row.isEmpty()) row.resize(channels.size());
            row[column] = QString::number(sample.value, 'g', 17);
        }
    }
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) return false;
    QTextStream out(&file);
    out.setLocale(QLocale::c());
    out << "time_s";
    for (const Channel &channel : channels) out << ',' << escaped(channel.header);
    out << '\n';
    for (auto it = rows.cbegin(); it != rows.cend(); ++it) {
        out << QString::number(double(it.key()) / 1000000.0, 'f', 6);
        for (const QString &value : it.value()) out << ',' << value;
        out << '\n';
    }
    out.flush();
    if (out.status() != QTextStream::Ok) { file.cancelWriting(); return false; }
    return file.commit();
}
}
