#ifndef BODEPLOT_H
#define BODEPLOT_H

#include <QPoint>
#include <QSharedPointer>
#include <QVector>
#include <QWidget>

class QAbstractButton;
class QCPAxisTickerLog;
class QCPGraph;
class QCPItemStraightLine;
class QCPItemText;
class QCPItemTracer;
class QCustomPlot;
class QLabel;
class QToolButton;

// Stacked magnitude/phase plots with a shared logarithmic frequency range,
// supporting both closed-loop T(jw) and derived open-loop L(jw) views.
class BodePlotWidget : public QWidget
{
    Q_OBJECT

public:
    explicit BodePlotWidget(QWidget *parent = nullptr);

    // Fix the x span for the coming sweep so the curve grows into a stable frame.
    void setPlan(double fStartHz, double fEndHz);
    void beginSweep();
    void addPoint(double freqHz, double gainDb, double phaseDeg, quint8 satFlags = 0);
    void finishSweep();
    void clearData();

    bool openLoopMode() const { return m_openLoopMode; }
    void setOpenLoopMode(bool openLoop);

    bool minus3dBFrequency(double *fcHz) const;
    bool phaseMarginDeg(double *pmDeg, double *crossoverHz = nullptr) const;
    int saturatedPointCount() const;

    const QVector<double> &frequencies() const { return m_frequencies; }
    const QVector<double> &gainsDb() const { return m_gainsDb; }
    const QVector<double> &phasesDeg() const { return m_phasesDeg; }
    const QVector<double> &openGainsDb() const { return m_openGainsDb; }
    const QVector<double> &openPhasesDeg() const { return m_openPhasesDeg; }
    bool hasData() const { return !m_frequencies.isEmpty(); }

    bool exportCsv(const QString &path) const;
    void setExportEnabled(bool enabled);

signals:
    void exportRequested();
    void loopModeChanged(bool openLoop);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    QCustomPlot *m_magnitudePlot = nullptr;
    QCustomPlot *m_phasePlot = nullptr;
    QAbstractButton *m_loopModeToggle = nullptr;
    QToolButton *m_cursorButton = nullptr;
    QToolButton *m_exportButton = nullptr;
    QCPGraph *m_magnitudeGraph = nullptr;
    QCPGraph *m_phaseGraph = nullptr;
    QCPGraph *m_magnitudePointsGraph = nullptr;
    QCPGraph *m_phasePointsGraph = nullptr;
    QCPGraph *m_magnitudeSatGraph = nullptr;
    QCPGraph *m_phaseSatGraph = nullptr;
    QCPItemStraightLine *m_minus3dBDbLine = nullptr;
    QCPItemStraightLine *m_minus3dBFreqLine = nullptr;
    QCPItemText *m_minus3dBCaption = nullptr;
    QCPItemStraightLine *m_zeroDbLine = nullptr;
    QCPItemStraightLine *m_crossoverFreqLine = nullptr;
    QCPItemText *m_crossoverCaption = nullptr;
    QCPItemStraightLine *m_minus180DegLine = nullptr;
    QCPItemStraightLine *m_pmFreqLine = nullptr;
    QCPItemText *m_pmCaption = nullptr;
    QCPItemStraightLine *m_cursorMagnitudeLine = nullptr;
    QCPItemStraightLine *m_cursorPhaseLine = nullptr;
    QCPItemTracer *m_cursorMagnitudeRing = nullptr;
    QCPItemTracer *m_cursorPhaseRing = nullptr;
    QCPItemText *m_cursorMagnitudeText = nullptr;
    QCPItemText *m_cursorPhaseText = nullptr;
    QSharedPointer<QCPAxisTickerLog> m_xTicker;
    QVector<double> m_frequencies;
    QVector<double> m_gainsDb;
    QVector<double> m_phasesDeg;
    QVector<double> m_openGainsDb;
    QVector<double> m_openPhasesDeg;
    QVector<quint8> m_satFlags;
    double m_fStartHz = 1.0;
    double m_fEndHz = 1000.0;
    bool m_hasPlan = false;
    bool m_openLoopMode = false;
    bool m_sweepFinished = false;
    bool m_userAdjustedRanges = false;
    bool m_initialized = false;
    bool m_cursorDragging = false;
    bool m_cursorVisible = false;
    double m_cursorFrequencyHz = 1.0;

    void applyDataToGraphs();
    void updateRanges();
    void updateYRanges();
    void updateMarker();
    void setClosedMarkerVisible(bool visible);
    void setOpenMarkerVisible(bool visible);
    void setCursorFrequency(double frequencyHz);
    void updateCursorItems();
    void updateCursorFromPlot(QCustomPlot *plot, const QPoint &position);
};

#endif // BODEPLOT_H
