#ifndef BODEPLOT_H
#define BODEPLOT_H

#include <QSharedPointer>
#include <QVector>
#include <QWidget>
#include <QPoint>

class QCPAxisTickerLog;
class QCPGraph;
class QCPItemStraightLine;
class QCPItemText;
class QCustomPlot;
class QToolButton;
class QLabel;

// Stacked magnitude/phase plots with a shared logarithmic frequency range.
class BodePlotWidget : public QWidget
{
    Q_OBJECT

public:
    explicit BodePlotWidget(QWidget *parent = nullptr);

    // Fix the x span for the coming sweep so the curve grows into a stable frame.
    void setPlan(double fStartHz, double fEndHz);
    void beginSweep();
    void addPoint(double freqHz, double gainDb, double phaseDeg);
    void finishSweep();
    void clearData();

    bool minus3dBFrequency(double *fcHz) const;
    const QVector<double> &frequencies() const { return m_frequencies; }
    const QVector<double> &gainsDb() const { return m_gainsDb; }
    const QVector<double> &phasesDeg() const { return m_phasesDeg; }
    bool hasData() const { return !m_frequencies.isEmpty(); }

    bool exportCsv(const QString &path) const;
    void setExportEnabled(bool enabled);

signals:
    void exportRequested();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    QCustomPlot *m_magnitudePlot = nullptr;
    QCustomPlot *m_phasePlot = nullptr;
    QToolButton *m_cursorButton = nullptr;
    QToolButton *m_exportButton = nullptr;
    QCPGraph *m_magnitudeGraph = nullptr;
    QCPGraph *m_phaseGraph = nullptr;
    QCPItemStraightLine *m_minus3dBDbLine = nullptr;
    QCPItemStraightLine *m_minus3dBFreqLine = nullptr;
    QCPItemText *m_minus3dBCaption = nullptr;
    QCPItemStraightLine *m_cursorMagnitudeLine = nullptr;
    QCPItemStraightLine *m_cursorPhaseLine = nullptr;
    QCPItemText *m_cursorMagnitudeText = nullptr;
    QCPItemText *m_cursorPhaseText = nullptr;
    QSharedPointer<QCPAxisTickerLog> m_xTicker;
    QVector<double> m_frequencies;
    QVector<double> m_gainsDb;
    QVector<double> m_phasesDeg;
    double m_fStartHz = 1.0;
    double m_fEndHz = 1000.0;
    bool m_hasPlan = false;
    bool m_userAdjustedRanges = false;
    bool m_initialized = false;
    bool m_cursorDragging = false;
    bool m_cursorVisible = false;
    double m_cursorFrequencyHz = 1.0;

    void applyDataToGraphs();
    void updateRanges();
    void updateMarker();
    void setMarkerVisible(bool visible);
    void setCursorFrequency(double frequencyHz);
    void updateCursorItems();
    void updateCursorFromPlot(QCustomPlot *plot, const QPoint &position);
    static QVector<double> smoothSeries(const QVector<double> &x, const QVector<double> &y);
};

#endif // BODEPLOT_H
