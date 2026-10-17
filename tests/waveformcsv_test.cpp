#include "waveformcsv.h"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <QFile>
#include <QLocale>
#include <cstdio>
#include <cstdlib>
#include <limits>

void require(bool condition, const char *message)
{
    if (!condition) { std::fprintf(stderr, "%s\n", message); std::exit(1); }
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryDir dir;
    require(dir.isValid(), "Temporary directory failed");
    QLocale::setDefault(QLocale(QLocale::German));
    const QVector<WaveformCsv::Channel> channels = {
        {QStringLiteral("ia (A)"), {{60.001, 1.25}, {0.001, 2}, {60.002, 3}}},
        {QStringLiteral("quoted,\"channel\" (V)"), {{60.00100000001, -4.5}, {60.003, 0}}},
        {QStringLiteral("empty"), {{60.001, std::numeric_limits<double>::quiet_NaN()}}}
    };
    const QString path = dir.filePath(QStringLiteral("wave.csv"));
    require(WaveformCsv::save(path, channels), "CSV save failed");
    QFile file(path);
    require(file.open(QIODevice::ReadOnly), "CSV read failed");
    const QByteArray expected = "time_s,\"ia (A)\",\"quoted,\"\"channel\"\" (V)\",\"empty\"\n"
                              "0.001000,2,,\n60.001000,1.25,-4.5,\n60.002000,3,,\n60.003000,,0,\n";
    QByteArray actual = file.readAll();
    actual.replace("\r\n", "\n");
    require(actual == expected, "CSV merge, escaping, missing values, or locale incorrect");
    require(!WaveformCsv::save(dir.filePath(QStringLiteral("missing/wave.csv")), channels), "Invalid path accepted");
    return 0;
}
