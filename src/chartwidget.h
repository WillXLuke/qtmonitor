#ifndef CHARTWIDGET_H
#define CHARTWIDGET_H

#include <QOpenGLWidget>
#include <QMap>
#include <QHash>
#include <QVector>
#include <QPointF>
#include <QColor>
#include <QString>
#include <QElapsedTimer>
#include <QMenu>
#include <QContextMenuEvent>
#include "temperaturemodel.h"

class ChartWidget : public QOpenGLWidget
{
    Q_OBJECT

public:
    struct Series
    {
        QString name;
        // Only the points inside the current visible time window are copied
        // here (see buildSeries). This keeps per-rebuild cost proportional to
        // the on-screen data, not the full retained history, which is the fix
        // for the "chart gets laggy with large windows / large data" bug.
        QVector<double> times;
        QVector<double> values;
        QColor color;
        bool visible = true;
        bool alarm = false;
        // True min/max of the raw samples that fall inside the visible
        // window. Used for auto-scaling the Y-axis. For long windows the
        // downsampling step emits per-bucket means, which would otherwise
        // flatten sharp spikes and make the auto-scale oscillate as buckets
        // slide in and out of the window.
        double minValue = 0.0;
        double maxValue = 0.0;
    };

    explicit ChartWidget(QWidget *parent = nullptr);

    void setModel(TemperatureModel *model);
    TemperatureModel *model() const { return m_model; }
    void setVisibleSensors(const QStringList &names);
    void setAllSensorNames(const QStringList &names);
    void setSelectedSensor(const QString &name);
    QString selectedSensor() const;

    void setTimeWindow(double seconds);
    void setPaused(bool paused);
    void setYAxisRange(double min, double max);
    void autoScaleY();

    void exportImage(const QString &path, int width, int height);

    void setUnitSuffix(const QString &suffix);
    void setGridEnabled(bool enabled);
    void setAlarmThreshold(double value);
    void setAlarmSensors(const QStringList &names);

    void setSensorColor(const QString &name, const QColor &color);
    QColor sensorColorFor(const QString &name) const;

    double visibleMinTime() const;
    double visibleMaxTime() const;

    void setDarkTheme(bool dark);
    bool isDarkTheme() const;

    QStringList allSeriesNames() const;
    QString formatTime(double t) const;

    // Benchmark helper: forces a full-range rebuild exactly like the old
    // per-paintEvent code path did, so we can measure the old cost for
    // comparison. Used by verify_fix only.
    void forceFullRebuildForBenchmark() { m_seriesDirty = true; buildSeries(true); }
    void rebuildWindowedForBenchmark() { m_seriesDirty = true; buildSeries(false); }

signals:
    void pointHovered(const QString &sensor, double time, double value);
    void sensorSelected(const QString &sensor);
    void sensorColorChanged(const QString &sensor, const QColor &color);
    void rangeChanged(double min, double max);

protected:
    void initializeGL() override;
    void resizeGL(int w, int h) override;
    void paintGL() override;
    void resizeEvent(QResizeEvent *) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void leaveEvent(QEvent *) override;
    void contextMenuEvent(QContextMenuEvent *event) override;

private:
    void buildSeries(bool fullRange = false);
    void renderTo(QPainter &p);
    QRect graphRect() const;
    QPointF mapToScreen(const QRect &r, double t, double v, double tMin, double tMax, double vMin, double vMax) const;
    void drawGrid(QPainter &p, const QRect &rect, double tMin, double tMax, double vMin, double vMax);
    void drawSeries(QPainter &p, const QRect &rect, const Series &series, double tMin, double tMax, double vMin, double vMax);
    void drawCursor(QPainter &p, const QRect &rect, double tMin, double tMax, double vMin, double vMax);
    QColor defaultSensorColor(int index) const;
    QColor stableColorForName(const QString &name) const;
    int seriesIndexForName(const QString &name) const;
    double lastTime() const;
    void emitSelection();
    QString nearestSensorAt(const QPoint &pos, double &outTime, double &outValue, double tMin, double tMax, double vMin, double vMax) const;

    TemperatureModel *m_model = nullptr;
    QStringList m_visibleSensors;
    QStringList m_allSensorNames;
    QString m_selectedSensor;
    QVector<Series> m_series;
    QMap<QString, QColor> m_customColors;
    QElapsedTimer m_elapsedTimer;
    bool m_seriesDirty = true;

    double m_yMin = 0.0, m_yMax = 100.0;
    bool m_yAuto = true;
    double m_timeWindow = 3600.0;
    double m_alarmThreshold = 80.0;
    QStringList m_alarmSensors;

    QString m_unitSuffix = "°C";
    bool m_gridEnabled = true;
    bool m_paused = false;
    bool m_darkTheme = false;

    // CPU-perf cache: visible-window min/max and auto-scaled Y bounds are
    // computed once when buildSeries() runs, then reused by paintEvent so
    // we never re-scan every visible point on every repaint. The cached
    // values are invalidated together with the series itself. The previous
    // pixmap-backbuffer idea was tried and removed: drawGrid draws axis
    // labels in widget coordinates that extend beyond the chart's inner
    // rectangle, and a translate-to-pixmap-origin trick clipped them into
    // negative or out-of-pixmap space, hiding the axes.
    bool m_boundsDirty = true;
    double m_cachedTMin = 0.0;
    double m_cachedTMax = 0.0;
    double m_cachedYMin = 0.0;
    double m_cachedYMax = 100.0;
    bool m_cachedHasData = false;

    // Per-sensor downsampled cache. The downsampling step in buildSeries()
    // is the dominant CPU cost for long time windows (5+ min, where the
    // raw per-sample data far exceeds pixelWidth), so we remember the
    // result of the previous aggregation keyed by (tMin, tMax, pixelWidth,
    // latestTime-of-sensor) with tMin/tMax quantized to the integer second.
    // A hit therefore only fires when the visible window is identical to the
    // previous frame at 1-second granularity — any sub-second drift (from
    // the sliding live edge, or from the auto-zoom / minSpan adjustments
    // applied while the data range is still shorter than the selected
    // window) forces a rebuild instead of reusing an aggregation computed
    // for a different window. The previous integer-bucket key
    // (floor(tMin / bucketWidth)) was coarser than the actual tMin motion
    // on 30 min+ windows and caused the once-per-second whole-curve jump.
    struct DownsampleCacheEntry {
        QVector<double> times;
        QVector<double> values;
        double keyTMin = 0.0;
        double keyTMax = 0.0;
        int keyPixelWidth = 0;
        double keyLatestTime = 0.0;
        double cachedMinValue = 0.0;
        double cachedMaxValue = 100.0;
        bool valid = false;
    };
    QHash<QString, DownsampleCacheEntry> m_downsampledCache;

    QPoint m_mousePos;
    bool m_showCursor = false;
    bool m_mousePanning = false;
    QPoint m_lastMousePos;
    QString m_contextSensor;

    // Whether the chart is currently rendering through a GPU-backed OpenGL
    // surface (true) or via Qt's CPU raster engine (false). Set in
    // initializeGL() — if the platform cannot provide a GL context,
    // initializeGL is never called and paintEvent() is used instead.
    bool m_useGL = false;
};

#endif // CHARTWIDGET_H
