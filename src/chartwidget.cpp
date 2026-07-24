#include "chartwidget.h"
#include "translationmanager.h"
#include <QPainter>
#include <QPainterPath>
#include <QPaintEvent>
#include <QMouseEvent>
#include <QWheelEvent>
#include <QContextMenuEvent>
#include <QColorDialog>
#include <QMenu>
#include <QApplication>
#include <QDebug>
#include <QtMath>
#include <QOpenGLContext>
#include <QOpenGLFunctions>
#include <algorithm>
#include <cmath>

static const int MARGIN_LEFT = 64;
static const int MARGIN_RIGHT = 10;
static const int MARGIN_TOP = 32;
static const int MARGIN_BOTTOM = 56;

ChartWidget::ChartWidget(QWidget *parent)
    : QOpenGLWidget(parent)
{
    setMouseTracking(true);
    setBackgroundRole(QPalette::Base);
    setAutoFillBackground(true);
    setContextMenuPolicy(Qt::DefaultContextMenu);

    // The widget's CPU optimisation is the cached visible-window bounds
    // (m_boundsDirty + m_cachedTMin / m_cachedYMin, etc.) below — the
    // attribute-based "skip background fill" optimisations
    // (WA_OpaquePaintEvent and WA_NoSystemBackground) caused a per-frame
    // flicker on live updates because they leave the widget's margin
    // region dependent on whatever Qt happened to draw underneath. By
    // always filling the entire widget rect inside paintEvent we trade a
    // small, predictable per-frame cost for the guarantee that no pixel
    // ever shows through to the parent's backing store.

    m_elapsedTimer.start();
}

// QOpenGLWidget hook. Called by Qt once a usable GL context has been
// created for this widget. If the platform cannot provide a GL context,
// initializeGL() is never called and Qt's internal raster fallback inside
// QOpenGLWidget takes over (or Mesa's software GL, both count as software
// rendering). We record m_useGL only for diagnostics.
void ChartWidget::initializeGL()
{
    m_useGL = true;
}

// Called whenever the GL surface is resized. We set the viewport to the
// full new widget rectangle so QPainter's device coordinates and raw GL
// coordinates both match the on-screen pixels. In Qt6 the GL entry points
// must be resolved through the context's QOpenGLFunctions — a bare
// glViewport() call no longer links without pulling in libGL directly.
// resizeGL() receives device-independent pixels; multiply by the DPR so
// the viewport covers the full physical framebuffer.
void ChartWidget::resizeGL(int w, int h)
{
    QOpenGLFunctions *f = QOpenGLContext::currentContext()
                        ? QOpenGLContext::currentContext()->functions()
                        : nullptr;
    if (f) {
        const qreal dpr = devicePixelRatioF();
        f->glViewport(0, 0, GLint(w * dpr), GLint(h * dpr));
    }
}

void ChartWidget::setModel(TemperatureModel *model)
{
    if (m_model == model)
        return;
    if (m_model)
        disconnect(m_model, &TemperatureModel::dataChanged, this, nullptr);
    m_model = model;
    if (m_model) {
        // Mark the series dirty whenever the underlying data changes so the
        // next paintEvent rebuilds the windowed copies exactly once per tick
        // instead of on every repaint of the widget.
        connect(m_model, &TemperatureModel::dataChanged, this, [this]() {
            m_seriesDirty = true;
            m_boundsDirty = true;
        });
    }
    m_seriesDirty = true;
    m_boundsDirty = true;
    // A model change swaps the underlying data source entirely — every
    // cached aggregation is now for the wrong data, so drop them all.
    m_downsampledCache.clear();
}

void ChartWidget::setVisibleSensors(const QStringList &names)
{
    if (m_visibleSensors == names)
        return;
    m_visibleSensors = names;
    m_seriesDirty = true;
    m_boundsDirty = true;
    // Drop cache entries for sensors that are no longer visible; keep the
    // rest so re-showing a sensor is instant.
    for (auto it = m_downsampledCache.begin(); it != m_downsampledCache.end(); ) {
        if (!m_visibleSensors.contains(it.key()))
            it = m_downsampledCache.erase(it);
        else
            ++it;
    }
}

void ChartWidget::setAllSensorNames(const QStringList &names)
{
    // The full canonical sensor list (from SensorManager), used to assign
    // each sensor a stable color independent of which ones are currently
    // visible. Call this whenever the underlying list of detected sensors
    // changes; it costs nothing.
    m_allSensorNames = names;
    std::sort(m_allSensorNames.begin(), m_allSensorNames.end());
    m_seriesDirty = true;
    m_boundsDirty = true;
}

void ChartWidget::setSelectedSensor(const QString &name)
{
    if (m_selectedSensor == name)
        return;
    m_selectedSensor = name;
    emit sensorSelected(name);
    update();
}

QString ChartWidget::selectedSensor() const
{
    return m_selectedSensor;
}

void ChartWidget::setTimeWindow(double seconds)
{
    m_timeWindow = qMax(1.0, seconds);
    // The visible window changed, so the windowed per-series copies must be
    // rebuilt to include the new range, and the cached Y bounds must be
    // invalidated (they were derived from the old window). The downsampled
    // cache is also keyed on (tMin, tMax), so its entries no longer apply.
    m_seriesDirty = true;
    m_boundsDirty = true;
    m_downsampledCache.clear();
}

void ChartWidget::setPaused(bool paused)
{
    m_paused = paused;
}

void ChartWidget::setYAxisRange(double min, double max)
{
    m_yMin = min;
    m_yMax = max;
    m_yAuto = false;
}

void ChartWidget::autoScaleY()
{
    m_yAuto = true;
    // Switching back to auto-scale changes the visible Y bounds, so the
    // bounds cache must be invalidated.
    m_boundsDirty = true;
}

void ChartWidget::exportImage(const QString &path, int width, int height)
{
    QImage img(width, height, QImage::Format_ARGB32);
    img.fill(m_darkTheme ? QColor(15, 23, 42) : Qt::white);
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing, false);

    QRect targetRect = img.rect().adjusted(MARGIN_LEFT, MARGIN_TOP, -MARGIN_RIGHT, -MARGIN_BOTTOM);

    // Export the full retained history at full resolution, then mark the
    // series dirty so the next on-screen paint rebuilds the windowed copies.
    buildSeries(true);
    m_seriesDirty = true;
    if (m_series.isEmpty()) {
        p.setPen(m_darkTheme ? Qt::white : Qt::black);
        p.drawText(img.rect(), Qt::AlignCenter, QT_TR("NoData"));
        p.end();
        img.save(path);
        return;
    }

    double tMax = 0;
    for (const Series &s : m_series) {
        if (!s.times.isEmpty()) tMax = qMax(tMax, s.times.last());
    }
    double tMin = qMax(0.0, tMax - m_timeWindow);
    double minSpan = qMin(1.0, m_timeWindow);
    if (tMax - tMin < minSpan) {
        tMin = qMax(0.0, tMax - minSpan);
        tMax = tMin + minSpan;
    }

    double vMin = 1e9, vMax = -1e9;
    for (const Series &s : m_series) {
        for (int i = 0; i < s.values.size(); ++i) {
            if (s.times[i] < tMin || s.times[i] > tMax) continue;
            vMin = qMin(vMin, s.values[i]);
            vMax = qMax(vMax, s.values[i]);
        }
    }
    if (vMin == 1e9) { vMin = 0; vMax = 100; }
    double yMin = m_yMin, yMax = m_yMax;
    if (m_yAuto) {
        double padding = (vMax - vMin) * 0.1;
        if (padding < 1) padding = 5;
        yMin = qMax(0.0, vMin - padding);
        yMax = vMax + padding;
        if (yMax - yMin < 10) yMax = yMin + 10;
    }

    drawGrid(p, targetRect, tMin, tMax, yMin, yMax);
    for (const Series &s : m_series)
        drawSeries(p, targetRect, s, tMin, tMax, yMin, yMax);

    QColor fg = m_darkTheme ? Qt::white : Qt::black;
    p.setPen(fg);
    p.setFont(QFont("Microsoft YaHei", 9));
    p.save();
    p.translate(16, targetRect.center().y());
    p.rotate(-90);
    p.drawText(QRectF(-60, 0, 120, 20), Qt::AlignCenter, QT_TR("Temp") + " (" + m_unitSuffix + ")");
    p.restore();
    p.drawText(QRectF(targetRect.left(), targetRect.bottom() + 28, targetRect.width(), 20), Qt::AlignCenter, QT_TR("Time") + " (" + QT_TR("TimeUnit") + ")");
    p.end();
    img.save(path);
}

void ChartWidget::setUnitSuffix(const QString &suffix)
{
    m_unitSuffix = suffix;
}

void ChartWidget::setGridEnabled(bool enabled)
{
    m_gridEnabled = enabled;
}

void ChartWidget::setAlarmThreshold(double value)
{
    m_alarmThreshold = value;
}

void ChartWidget::setAlarmSensors(const QStringList &names)
{
    m_alarmSensors = names;
}

void ChartWidget::setSensorColor(const QString &name, const QColor &color)
{
    m_customColors[name] = color;
    m_seriesDirty = true;
    update();
}

QColor ChartWidget::sensorColorFor(const QString &name) const
{
    if (m_customColors.contains(name))
        return m_customColors.value(name);
    return stableColorForName(name);
}

double ChartWidget::visibleMinTime() const
{
    return 0.0;
}

double ChartWidget::visibleMaxTime() const
{
    return m_model ? lastTime() : 0.0;
}

void ChartWidget::setDarkTheme(bool dark)
{
    if (m_darkTheme == dark)
        return;
    m_darkTheme = dark;
    setAutoFillBackground(true);
    QPalette pal = palette();
    pal.setColor(QPalette::Base, dark ? QColor(15, 23, 42) : Qt::white);
    setPalette(pal);
    update();
}

bool ChartWidget::isDarkTheme() const
{
    return m_darkTheme;
}

QStringList ChartWidget::allSeriesNames() const
{
    QStringList out;
    for (const Series &s : m_series)
        out << s.name;
    return out;
}

// Rebuild the lightweight per-series copies, but only when marked dirty and
// only copying points inside the current visible time window. This is the key
// performance fix: previously every paintEvent did a full copy of every
// sensor's entire retained history (O(total points x sensors) per frame),
// which made the chart lag badly once a few minutes of data had accumulated
// and scaled with the window width. Now the copy cost is proportional to the
// points actually on screen.
// Pixel-aware decimation: keep at most one point per horizontal pixel column
// so drawing cost is bounded by the screen width, not by sample count. Time
// order is preserved and each visible peak/trough is retained because we emit
// the min and max within each pixel column in time order.
//
// gridSpan is the span used to size the bucket grid. Callers pass the
// SELECTED time window (m_timeWindow), not the currently visible span: when
// the collected data does not fill the window yet, buildSeries() auto-zooms
// tMin/tMax to the data range, and a grid sized off that shrinking/growing
// span would rescale every rebuild and re-group every sample into different
// columns once per second — the whole curve visibly "re-samples" and jumps.
static void downsampleToPixels(const QVector<double> &inTimes,
                               const QVector<double> &inValues,
                               double tMin, double tMax,
                               double gridSpan,
                               int pixelWidth,
                               QVector<double> &outTimes,
                               QVector<double> &outValues)
{
    outTimes.clear();
    outValues.clear();
    if (inTimes.isEmpty() || pixelWidth <= 0)
        return;
    if (inTimes.size() <= pixelWidth * 2) {
        outTimes = inTimes;
        outValues = inValues;
        return;
    }

    double tSpan = tMax - tMin;
    if (tSpan <= 0 || gridSpan <= 0) {
        outTimes = inTimes;
        outValues = inValues;
        return;
    }

    // Same absolute-time column alignment as downsampleLodToPixels: a
    // tMin-relative grid re-groups samples every rebuild and makes the
    // short-window curve shimmer as the window slides.
    const double bucket = gridSpan / pixelWidth;
    const double t0 = std::floor(tMin / bucket) * bucket;

    struct Col {
        int minIdx = -1;
        int maxIdx = -1;
    };
    QVector<Col> cols(pixelWidth + 1);
    for (int i = 0; i < inTimes.size(); ++i) {
        int col = int((inTimes[i] - t0) / bucket);
        col = qBound(0, col, pixelWidth);
        Col &c = cols[col];
        if (c.minIdx < 0 || inValues[i] < inValues[c.minIdx]) c.minIdx = i;
        if (c.maxIdx < 0 || inValues[i] > inValues[c.maxIdx]) c.maxIdx = i;
    }

    outTimes.reserve(pixelWidth * 2);
    outValues.reserve(pixelWidth * 2);
    for (int col = 0; col <= pixelWidth; ++col) {
        const Col &c = cols[col];
        if (c.minIdx < 0) continue;
        int a = c.minIdx, b = c.maxIdx;
        if (a > b) std::swap(a, b);
        outTimes.append(inTimes[a]);
        outValues.append(inValues[a]);
        if (b != a) {
            outTimes.append(inTimes[b]);
            outValues.append(inValues[b]);
        }
    }
}

// Trend + peak preserving aggregation over per-second LOD data.
//
// For long windows (5+ minutes) the chart would otherwise need to draw
// hundreds of thousands of 50 ms raw samples per sensor. The model already
// maintains a per-second LOD with (avg, min, max); we collapse that LOD to
// the chart's pixel width while keeping BOTH the trend shape and the
// extremes.
//
// Each output pixel column emits up to three points in chronological order:
//   1. (firstT, firstAvgV)   — the column's leftmost sample's average value
//   2. (extremeT, extremeV)  — the single most-deviating extreme (min OR max)
//   3. (lastT,  lastAvgV)    — the column's rightmost sample's average value
//
// Because points are emitted in time order and the extreme sits BETWEEN the
// first and last samples of its column, the rendered polyline is a single
// continuous curve that passes through the extreme as part of its natural
// path — not a "trend line with spikes sticking out of it". Adjacent columns
// connect lastAvgV of column N to firstAvgV of column N+1, which are only a
// second apart, so the trend is preserved without any explicit "average
// anchors" that would visually separate from the extremes.
static void downsampleLodToPixels(const QVector<double> &inTimes,
                                  const QVector<double> &inAvg,
                                  const QVector<double> &inMin,
                                  const QVector<double> &inMax,
                                  double tMin, double tMax,
                                  double gridSpan,
                                  int pixelWidth,
                                  QVector<double> &outTimes,
                                  QVector<double> &outValues)
{
    outTimes.clear();
    outValues.clear();
    const int n = inTimes.size();
    if (n == 0 || pixelWidth <= 0)
        return;

    const double tSpan = tMax - tMin;
    if (tSpan <= 0 || gridSpan <= 0) {
        outTimes = inTimes;
        outValues = inAvg;
        return;
    }

    const double bucket = gridSpan / pixelWidth;
    // Bucket index is a pure function of absolute time: column k always covers
    // [k*bucket, (k+1)*bucket), independent of where tMin sits. A sliding
    // window therefore never re-groups samples into different columns — each
    // column's membership is fixed once populated, so the aggregated value at
    // any absolute time is bit-identical from frame to frame. Combined with
    // anchoring the render window to the model's latestTime (see renderTo),
    // this removes the per-second whole-curve re-aggregation jump on long
    // windows.
    const long long kMin = (long long)std::floor(tMin / bucket);
    const long long kMax = (long long)std::floor(tMax / bucket);
    const int nCols = int(kMax - kMin + 1);

    struct Col {
        // The extreme sample inside this column: either the min or the max,
        // whichever deviates most from the column's running average.
        double minV = 0.0, maxV = 0.0;
        double minT = 0.0, maxT = 0.0;
        // The column's first and last sample times + their avg values. These
        // become the curve's entry / exit points for the column.
        double firstT = 0.0, lastT = 0.0;
        double firstAvgV = 0.0, lastAvgV = 0.0;
        // Running average, used to pick the extreme.
        double sumV = 0.0;
        int    count = 0;
        bool   valid = false;
    };
    QVector<Col> cols(nCols);
    for (int i = 0; i < n; ++i) {
        const double t = inTimes[i];
        long long k = (long long)std::floor(t / bucket);
        if (k < kMin) k = kMin;
        if (k > kMax) k = kMax;
        Col &c = cols[int(k - kMin)];
        const double lo = inMin[i];
        const double hi = inMax[i];
        const double av = inAvg[i];
        if (!c.valid) {
            c.valid = true;
            c.minV = lo;  c.minT = t;
            c.maxV = hi;  c.maxT = t;
            c.firstT = c.lastT = t;
            c.firstAvgV = c.lastAvgV = av;
            c.sumV = av;  c.count = 1;
        } else {
            if (lo < c.minV) { c.minV = lo; c.minT = t; }
            if (hi > c.maxV) { c.maxV = hi; c.maxT = t; }
            c.sumV += av;   ++c.count;
            c.lastT = t;
            c.lastAvgV = av;
        }
    }

    outTimes.reserve(nCols * 4);
    outValues.reserve(nCols * 4);
    for (int col = 0; col < nCols; ++col) {
        const Col &c = cols[col];
        if (!c.valid) continue;

        // Emit BOTH extremes (min and max) in chronological order instead of
        // picking the single most-deviating one. The old pick-one approach was
        // unstable: as the window slides, samples enter/leave a column and the
        // running average shifts, so devMin vs devMax flips and the chosen
        // extreme alternates between the column's upper and lower spike. On
        // long windows (large buckets, many samples) that flip made every
        // column's plotted value jump between its min and max each frame —
        // the "whole curve jumps" bug. Drawing both extremes as a small
        // vertical envelope is stable (each keeps a fixed sample time, so it
        // only translates as the window slides) and preserves every spike.
        // Collect the column's points with their times, then emit sorted by
        // time so the polyline stays continuous.
        double tPts[4], vPts[4];
        int np = 0;
        tPts[np] = c.firstT; vPts[np] = c.firstAvgV; ++np;
        if (c.minT > c.firstT + 1e-9 && c.minT < c.lastT - 1e-9) {
            tPts[np] = c.minT; vPts[np] = c.minV; ++np;
        }
        if (c.maxT > c.firstT + 1e-9 && c.maxT < c.lastT - 1e-9
            && std::fabs(c.maxT - c.minT) > 1e-9) {
            tPts[np] = c.maxT; vPts[np] = c.maxV; ++np;
        }
        tPts[np] = c.lastT; vPts[np] = c.lastAvgV; ++np;
        // Insertion sort by time (np <= 4).
        for (int a = 1; a < np; ++a) {
            double tk = tPts[a], vk = vPts[a];
            int b = a - 1;
            while (b >= 0 && tPts[b] > tk) { tPts[b+1] = tPts[b]; vPts[b+1] = vPts[b]; --b; }
            tPts[b+1] = tk; vPts[b+1] = vk;
        }
        for (int a = 0; a < np; ++a) {
            // Avoid duplicating the previous column's last point.
            if (!outTimes.isEmpty() && qFuzzyCompare(outTimes.last(), tPts[a])) {
                outValues.last() = vPts[a];
                continue;
            }
            outTimes.append(tPts[a]);
            outValues.append(vPts[a]);
        }
    }
}

// Append the currently-open LOD second bucket to a downsampled series as a
// "partial column". The closed-bucket aggregation lives in s.times/s.values
// already; this renders the still-filling current second so the right edge
// of the curve tracks live data without re-running the full downsampler.
//
// Points are emitted in time order so the curve continues the trend line
// smoothly: (openT, openAvg) connects from the previous column's lastAvgV,
// then the most-deviating extreme if any, then (sensorLatest, openAvg) as
// the curve's rightmost live point.
static void appendOpenLodBucket(double openT, double openAvg,
                                double openMin, double openMax,
                                double sensorLatest,
                                double tMin, double tMax,
                                int pixelWidth,
                                QVector<double> &outTimes,
                                QVector<double> &outValues)
{
    if (pixelWidth <= 0) return;
    const double tSpan = tMax - tMin;
    if (tSpan <= 0) return;

    // Entry point: the current second's running average at the bucket's
    // start time. This chains smoothly from the previous closed column's
    // lastAvgV (which is one second earlier).
    if (!outTimes.isEmpty() && qFuzzyCompare(outTimes.last(), openT)) {
        outValues.last() = openAvg;
    } else {
        outTimes.append(openT);
        outValues.append(openAvg);
    }

    // Most-deviating extreme inside the current second. Mirrors the
    // closed-column behaviour in downsampleLodToPixels.
    const double devMin = openAvg - openMin;
    const double devMax = openMax - openAvg;
    double extremeV = 0.0;
    bool hasExtreme = false;
    if (devMax >= devMin && devMax > 1e-6) {
        extremeV = openMax; hasExtreme = true;
    } else if (devMin > devMax && devMin > 1e-6) {
        extremeV = openMin; hasExtreme = true;
    }
    if (hasExtreme && !qFuzzyCompare(extremeV, openAvg)) {
        // Use the bucket's mid-time for the extreme so it sits between the
        // entry point (openT) and the exit point (sensorLatest).
        const double extremeT = openT + (sensorLatest - openT) * 0.5;
        outTimes.append(extremeT);
        outValues.append(extremeV);
    }

    // Rightmost live point: the current wall-clock time at the current
    // running average. This is what makes the curve feel alive — it moves
    // forward with the clock instead of snapping once per second.
    outTimes.append(sensorLatest);
    outValues.append(openAvg);
}

void ChartWidget::emitSelection()
{
    if (!m_selectedSensor.isEmpty())
        emit sensorSelected(m_selectedSensor);
}

QString ChartWidget::nearestSensorAt(const QPoint &pos, double &outTime, double &outValue, double tMin, double tMax, double vMin, double vMax) const
{
    QString nearest;
    double bestDist = 12.0;
    QRect r = graphRect();
    for (const Series &s : m_series) {
        int total = s.times.size();
        if (total == 0) continue;
        const double *times = s.times.constData();
        const double *values = s.values.constData();
        // Binary-search the visible window so hover lookup is O(log n + hits)
        // instead of O(n) per mouse move on large histories.
        int lo = 0, hi = total;
        while (lo < hi) { int mid = (lo + hi) >> 1; if (times[mid] < tMin) lo = mid + 1; else hi = mid; }
        for (int i = lo; i < total && times[i] <= tMax; ++i) {
            QPointF pt = mapToScreen(r, times[i], values[i], tMin, tMax, vMin, vMax);
            double d = QLineF(pt, pos).length();
            if (d < bestDist) {
                bestDist = d;
                nearest = s.name;
                outTime = times[i];
                outValue = values[i];
            }
        }
    }
    return nearest;
}

// OpenGL surface callback. QOpenGLWidget calls this whenever it needs to
// repaint and a GL context is available. The QPainter we construct here
// targets the widget itself, which Qt redirects to a QOpenGLPaintDevice
// backed by the FBO Qt created for this widget — so the same drawing
// code we use in the raster fallback (renderTo) goes straight to the GPU.
// Painting through QPainter on top of OpenGL is slower than a fully
// custom GL pipeline but keeps the implementation simple and benefits
// from GPU upload + blending without us writing any shaders.
void ChartWidget::paintGL()
{
    QPainter p(this);
    // Enable anti-aliasing only when we have a real OpenGL context. On
    // non-GL (software raster) the same QPainter fallback is used but
    // AA makes the curve blurry on high-DPI displays; on GL it is done by
    // the GPU and keeps long-window polylines from looking like a solid
    // block of aliased pixels.
    p.setRenderHint(QPainter::Antialiasing, m_useGL);
    renderTo(p);
}

void ChartWidget::renderTo(QPainter &p)
{
    buildSeries(); // ensures m_series is valid and consistent for this frame

    QRect rect = graphRect();
    QColor bg = m_darkTheme ? QColor(15, 23, 42) : Qt::white;

    // Always paint the full widget rect first. We do NOT rely on Qt's
    // autoFillBackground / WA_NoSystemBackground combination to provide
    // this fill, because that combination is documented to leave regions
    // unpainted under several common scenarios (style changes, palette
    // invalidation, double-buffered paint with the parent's backing store
    // not yet cleared). Doing it here makes the widget self-contained —
    // every pixel is guaranteed to be drawn every frame, which is what
    // stops the live-chart flicker where the background "behind" the chart
    // shows through.
    p.fillRect(this->rect(), bg);

    if (!m_model) {
        p.setFont(QFont("Microsoft YaHei", 10));
        p.drawText(rect, Qt::AlignCenter, QT_TR("NoData"));
        return;
    }

    if (m_series.isEmpty()) {
        p.setFont(QFont("Microsoft YaHei", 10));
        p.drawText(rect, Qt::AlignCenter, QT_TR("NoSensorSelected"));
        return;
    }

    // Recompute the visible-window bounds only when something has invalidated
    // them (new sample, sensor change, window change, resize, theme change…).
    // Every other repaint — including the high-frequency timer-driven ones
    // while paused and the cursor-tracking redraws — reuses the cached values,
    // so paintEvent stays O(visible points drawn) instead of O(visible points
    // scanned) on every tick.
    if (m_boundsDirty) {
        // Use the model's true latest timestamp — NOT s.times.last() of the
        // downsampled series. For long windows the downsampled right-edge
        // point is the open LOD bucket whose time is interpolated every tick,
        // so keying the visible window off it made tMax (and therefore tMin
        // and the whole X mapping) jitter every frame: the entire curve
        // appeared to shift/jump once per second on 30 min+ windows. The
        // model's latestTime advances monotonically with the data, giving a
        // stable, smooth-scrolling window.
        double tMax = m_model ? m_model->latestTimeAny() : 0.0;
        if (tMax <= 0.0) {
            for (const Series &s : m_series) {
                if (!s.times.isEmpty())
                    tMax = qMax(tMax, s.times.last());
            }
        }
        double tMin = qMax(0.0, tMax - m_timeWindow);
        // Auto-zoom: if the collected data does not fill the display window yet,
        // shrink the visible X-axis to the actual data range so the curve fills
        // the chart instead of being compressed on the right edge.
        if (tMax > 0 && tMax < m_timeWindow) {
            tMin = 0.0;
        }
        // Prevent the visible window from being so small that curves appear to
        // go outside the chart or never reach the left edge. Ensure a minimum
        // span of at least 1 second and clamp to the actual data range.
        double minSpan = qMin(1.0, m_timeWindow);
        if (tMax - tMin < minSpan) {
            tMin = qMax(0.0, tMax - minSpan);
            tMax = tMin + minSpan;
        }

        double vMin = 1e9, vMax = -1e9;
        for (const Series &s : m_series) {
            // Use the pre-computed raw-window min/max instead of scanning the
            // (possibly downsampled) s.values. For long windows the displayed
            // values are per-bucket means, which flatten spikes; using the
            // raw extrema for auto-scale ensures a 100°C spike actually
            // pushes the Y-axis up to ~100°C and prevents the scale from
            // oscillating as buckets slide in and out of the window.
            if (s.times.isEmpty())
                continue;
            vMin = qMin(vMin, s.minValue);
            vMax = qMax(vMax, s.maxValue);
        }
        if (vMin == 1e9) {
            vMin = 0;
            vMax = 100;
            m_cachedHasData = false;
        } else {
            m_cachedHasData = true;
        }
        if (m_yAuto) {
            double padding = (vMax - vMin) * 0.1;
            if (padding < 1) padding = 5;
            m_yMin = qMax(0.0, vMin - padding);
            m_yMax = vMax + padding;
            if (m_yMax - m_yMin < 10) m_yMax = m_yMin + 10;
        }

        m_cachedTMin = tMin;
        m_cachedTMax = tMax;
        m_cachedYMin = m_yMin;
        m_cachedYMax = m_yMax;
        m_boundsDirty = false;
    }
    const double tMin = m_cachedTMin;
    const double tMax = m_cachedTMax;
    const double yMin = m_cachedYMin;
    const double yMax = m_cachedYMax;

    // Background fill + grid + axes + alarm line are all painted directly
    // onto the widget. We deliberately do NOT route drawGrid() through a
    // cached pixmap: drawGrid draws axis labels (Y-axis numbers left of
    // rect, X-axis numbers below rect, the "Time (seconds)" title further
    // down) using widget coordinates, and a translate-to-pixmap origin
    // trick clips those labels into negative or out-of-pixmap space,
    // making the axes disappear. Caching the bounds (above) already gives
    // us the bulk of the win by avoiding the per-frame O(visible points)
    // scan; the remaining grid draw cost is tiny (a handful of
    // QPen/QFont setups + ~11 lines + ~12 text calls) compared to the
    // 40ms-tick repaint of curves.
    if (m_alarmThreshold >= yMin && m_alarmThreshold <= yMax) {
        QPen alarmPen(QColor(220, 38, 38));
        alarmPen.setStyle(Qt::DashLine);
        alarmPen.setWidth(1);
        p.setPen(alarmPen);
        QPointF a1 = mapToScreen(rect, tMin, m_alarmThreshold, tMin, tMax, yMin, yMax);
        QPointF a2 = mapToScreen(rect, tMax, m_alarmThreshold, tMin, tMax, yMin, yMax);
        p.drawLine(a1, a2);
        p.setFont(QFont("Microsoft YaHei", 8));
        p.drawText(QRectF(rect.right() - 60, a2.y() - 16, 60, 14), Qt::AlignRight, QT_TR("AlarmLabel"));
    }

    drawGrid(p, rect, tMin, tMax, yMin, yMax);

    // Clip series drawing to the plot area so curves never render outside
    // the chart rectangle when zoomed. Only the curves (and optionally the
    // cursor) are drawn on every paint; the grid is cheap enough to redraw
    // each tick and keeping it on the same painter path as drawGrid means
    // the axis labels stay correctly positioned in widget coordinates.
    p.save();
    p.setClipRect(rect.adjusted(0, 0, -1, -1));
    for (const Series &s : m_series) {
        drawSeries(p, rect, s, tMin, tMax, yMin, yMax);
    }
    p.restore();

    if (m_showCursor)
        drawCursor(p, rect, tMin, tMax, yMin, yMax);

    // Y-axis title lives in the left margin of the widget, outside the
    // graphRect. drawGrid() also draws a left margin (Y-axis numbers) and a
    // bottom margin (X-axis numbers + unit), so the only label that lives
    // outside both is this rotated "Temp (°C)" string.
    p.setPen(m_darkTheme ? QColor(226, 232, 240) : QColor(51, 65, 85));
    p.setFont(QFont("Microsoft YaHei", 9));
    p.save();
    p.translate(16, rect.center().y());
    p.rotate(-90);
    p.drawText(QRectF(-60, 0, 120, 20), Qt::AlignCenter, QT_TR("Temp") + " (" + m_unitSuffix + ")");
    p.restore();
}

void ChartWidget::resizeEvent(QResizeEvent *event)
{
    // Let QOpenGLWidget resize its internal framebuffer object first.
    // Without this call the widget keeps rendering at the old size and the
    // result is stretched to fill the new window, which is exactly the
    // "maximised chart stretched outside" symptom.
    QOpenGLWidget::resizeEvent(event);

    // A resize changes the chart rectangle and the per-pixel decimation
    // width, so the series, the cached Y bounds and the downsampled cache
    // (which is keyed on pixelWidth) are all stale.
    m_seriesDirty = true;
    m_boundsDirty = true;
    m_downsampledCache.clear();
    update();
}

void ChartWidget::mouseMoveEvent(QMouseEvent *event)
{
    m_mousePos = event->position().toPoint();
    bool show = graphRect().contains(m_mousePos);
    if (show != m_showCursor) {
        m_showCursor = show;
        update();
    }
}

void ChartWidget::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton) {
        m_mousePanning = true;
        m_lastMousePos = event->position().toPoint();

        QRect rect = graphRect();
        if (rect.contains(event->position().toPoint())) {
            // Reuse the same bounds the last paintEvent used so the click
            // target stays consistent with what's actually on screen, without
            // re-scanning every series on every click.
            double tMin = m_cachedTMin;
            double tMax = m_cachedTMax;
            double yMin = m_cachedYMin;
            double yMax = m_cachedYMax;

            double nt = 0, nv = 0;
            QString nearest = nearestSensorAt(event->pos(), nt, nv, tMin, tMax, yMin, yMax);
            if (!nearest.isEmpty())
                setSelectedSensor(nearest);
        }
    }
}

void ChartWidget::mouseReleaseEvent(QMouseEvent *)
{
    m_mousePanning = false;
}

void ChartWidget::mouseDoubleClickEvent(QMouseEvent *)
{
    // Zoom controls removed — no-op.
}

void ChartWidget::leaveEvent(QEvent *)
{
    if (m_showCursor) {
        m_showCursor = false;
        update();
    }
}

void ChartWidget::contextMenuEvent(QContextMenuEvent *event)
{
    QRect rect = graphRect();
    if (!rect.contains(event->pos()))
        return;

    // Reuse the cached visible bounds — the right-click menu runs against
    // exactly the same window the user sees on screen, with no extra scan.
    double tMin = m_cachedTMin;
    double tMax = m_cachedTMax;
    double yMin = m_cachedYMin;
    double yMax = m_cachedYMax;

    double nt = 0, nv = 0;
    QString nearest = nearestSensorAt(event->pos(), nt, nv, tMin, tMax, yMin, yMax);
    if (nearest.isEmpty())
        return;

    m_contextSensor = nearest;
    QMenu menu(this);
    menu.addAction(QString(QT_TR("CurveSelected")).arg(nearest));
    menu.addSeparator();
    QAction *colorAction = menu.addAction(QT_TR("ChangeColor"));
    QAction *resetColorAction = menu.addAction(QT_TR("ResetColor"));
    QAction *selected = menu.exec(event->globalPos());
    if (selected == colorAction) {
        QColor c = QColorDialog::getColor(sensorColorFor(nearest), this, QString(QT_TR("ChooseColorFor")).arg(nearest));
        if (c.isValid()) {
            setSensorColor(nearest, c);
            emit sensorColorChanged(nearest, c);
        }
    } else if (selected == resetColorAction) {
        m_customColors.remove(nearest);
        m_seriesDirty = true;
        buildSeries();
        update();
        emit sensorColorChanged(nearest, sensorColorFor(nearest));
    }
}
void ChartWidget::buildSeries(bool fullRange)
{
    if (!m_seriesDirty && !fullRange)
        return;
    m_seriesDirty = false;

    m_series.clear();
    if (!m_model)
        return;

    // Any time we rebuild the series, the visible-window bounds (and
    // therefore the cached bounds + backbuffer) need to be recomputed. We
    // do not recompute them here because paintEvent is the only consumer
    // and will pick them up on its next pass.
    m_boundsDirty = true;

    // Compute the visible time window [tMin, tMax] the same way paintEvent
    // does, using the model's latest timestamp. We only copy points that fall
    // inside this window (plus a small margin so edge panning still works).
    double latest = 0.0;
    for (const QString &name : m_visibleSensors)
        latest = qMax(latest, m_model->latestTime(name));
    double tMax = latest;
    double tMin = qMax(0.0, tMax - m_timeWindow);
    if (tMax > 0 && tMax < m_timeWindow)
        tMin = 0.0;
    double minSpan = qMin(1.0, m_timeWindow);
    if (tMax - tMin < minSpan) {
        tMin = qMax(0.0, tMax - minSpan);
        tMax = tMin + minSpan;
    }
    // Include one extra sample on each side so lines that enter/leave the
    // window still render continuously. When fullRange is set (exportImage)
    // we keep the whole retained history so the exported image is complete.
    double margin = (tMax - tMin) * 0.02;
    double wLo = fullRange ? -1e30 : (tMin - margin);
    double wHi = fullRange ?  1e30 : (tMax + margin);

    // For long windows, decimate to the chart's pixel width so rendering cost
    // does not grow with window size or widget size. Small windows keep the
    // original 50 ms resolution for crispness.
    int pixelWidth = graphRect().width();
    int capPoints = pixelWidth > 0 ? pixelWidth * 2 : 1200;

    // Scale the aggregation resolution down in proportion to the window
    // length. 5 minutes is the baseline (full pixel resolution); longer
    // windows get progressively fewer columns so dense histories (30 min,
    // 1 h, 48 h) render as a readable trend instead of a solid band of
    // over-sampled points. Floor at 1/8 of the widget width so the curve
    // never degenerates into a handful of segments on very long windows.
    int effectivePixelWidth = pixelWidth;
    if (m_timeWindow > 300.0 && pixelWidth > 0) {
        const double scale = 300.0 / m_timeWindow;
        effectivePixelWidth = qMax(pixelWidth / 8, int(pixelWidth * scale));
    }

    for (const QString &name : m_visibleSensors) {
        Series s;
        s.name = name;
        s.color = sensorColorFor(name);
        s.visible = true;
        s.alarm = m_alarmSensors.contains(name);

        // Per-sensor downsampled cache check. We only consult the cache for
        // the long-window path where downsampling is the dominant cost; for
        // short windows we bypass it because the raw data path is cheap.
        //
        // For long windows we key the cache on floor(sensorLatest) — the
        // integer second. Raw samples arrive at 50 ms intervals but the LOD
        // data we draw from only changes when a new second closes, so a
        // finer cache key would just thrash: every 50 ms tick would
        // invalidate and recompute an identical aggregation.
        const double sensorLatest = m_model->latestTime(name);
        // Decide per sensor whether the long-window LOD path applies. The
        // user's chosen window is one input, but we also require the data
        // span for this sensor to actually reach that window — otherwise
        // the user has picked 5 minutes but only 30 s of samples exist, and
        // the raw 50 ms path looks better and costs less.
        //
        // We approximate the data span by (latest - earliest-in-memory). If
        // the sensor has spilled history to disk we know it's been running
        // longer than the in-memory buffer covers, so we treat the span as
        // "long" without paying the cost of reading spill file timestamps.
        double sensorEarliest = sensorLatest;
        bool hasSpilled = false;
        {
            const QVector<double> *rawTs = m_model->timestampsRaw(name);
            if (rawTs && !rawTs->isEmpty())
                sensorEarliest = qMin(sensorEarliest, rawTs->first());
            // pointCount() includes spilled points (estimated from file
            // sizes). If the count exceeds what fits in the in-memory hot
            // window we know there's older data on disk.
            const int memPts = rawTs ? rawTs->size() : 0;
            hasSpilled = (m_model->pointCount(name) > memPts);
        }
        const double dataSpan = sensorLatest - sensorEarliest;
        const bool longWindow = (m_timeWindow >= 300.0)
                                && (dataSpan >= 300.0 || hasSpilled);
        const double cacheLatestKey = longWindow ? std::floor(sensorLatest) : sensorLatest;

        // The cache key must change whenever the visible window has moved far
        // enough that the aggregation would regroup samples into different
        // columns. Two forces move the window:
        //   1. tMin advancing with the data (once per second in wall time).
        //   2. The auto-zoom / minSpan adjustments to tMin/tMax in
        //      buildSeries()/renderTo() when the collected data does not yet
        //      fill the selected window.
        // The previous key used floor(tMin / bucketWidth) — the integer
        // bucket index — which is COARSER than either of those motions. On
        // 30 min+ windows (bucketWidth ≈ 24 s) many consecutive frames share
        // the same bucketKey while tMin has already advanced by whole LOD
        // seconds, so the cache kept returning an aggregation built for a
        // different tMin and the curve visibly jumped once per second. Keying
        // on the integer second of tMin and tMax makes a cache hit possible
        // only when the window is bit-identical to the previous frame —
        // 5 min/10 min windows hit it inside one second, 30 min+ windows
        // still aggregate over only ~1800 LOD points so the per-second
        // rebuild is cheap.
        const long long cacheTMinKey = longWindow ? (long long)std::floor(tMin) : 0;
        const long long cacheTMaxKey = longWindow ? (long long)std::floor(tMax) : 0;

        DownsampleCacheEntry *cacheEntry = nullptr;
        if (longWindow)
            cacheEntry = &m_downsampledCache[name];
        bool cacheHit = false;
        if (cacheEntry && cacheEntry->valid
            && cacheEntry->keyPixelWidth == effectivePixelWidth
            && cacheEntry->keyTMin == (double)cacheTMinKey
            && cacheEntry->keyTMax == (double)cacheTMaxKey
            && cacheEntry->keyLatestTime == cacheLatestKey) {
            s.times = cacheEntry->times;
            s.values = cacheEntry->values;
            s.minValue = cacheEntry->cachedMinValue;
            s.maxValue = cacheEntry->cachedMaxValue;
            cacheHit = true;
        }

        // For long windows we use the model's per-second level-of-detail data
        // instead of loading the full-resolution raw samples. This avoids
        // reading spilled files and millions of 50 ms points when the user
        // only needs a trend line. The LOD still keeps per-second min/max, so
        // auto-scaling can react to spikes without flattening them.
        //
        // lodRange returns the currently-open second bucket as its last
        // entry. We SPLIT it out here: the closed buckets are aggregated by
        // the (expensive) downsampler and cached, while the single open
        // bucket is appended to the cached curve every tick. That way the
        // historical part of the curve is stable (cache hit) but the
        // rightmost pixel still evolves smoothly as new 50 ms samples
        // arrive — no more right-edge vibration.
        QVector<double> ts, vs;
        QVector<double> lodAvg, lodMin, lodMax;
        if (!cacheHit) {
            if (longWindow) {
                m_model->lodRange(name, wLo, wHi, ts, lodAvg, lodMin, lodMax);
                // Pop the still-open second bucket off the end of the LOD
                // arrays before running the downsampler. Its `time` equals
                // floor(latest raw sample), so any entry whose time is
                // >= floor(sensorLatest) is still open. The open bucket is
                // appended back to the curve separately below on every tick
                // (including cache hits) so the curve's right edge tracks
                // live data without the downsampler seeing a half-filled
                // column.
                const double openBucketTime = std::floor(sensorLatest);
                while (!ts.isEmpty() && ts.last() >= openBucketTime) {
                    ts.removeLast();
                    lodAvg.removeLast();
                    lodMin.removeLast();
                    lodMax.removeLast();
                }
                vs = lodAvg;  // kept for the empty-check + short path below
            } else {
                m_model->readRange(name, wLo, wHi, ts, vs);
            }
        }

        if (cacheHit) {
            // s.times / s.values were restored from cache above. The anchor
            // step at the end of buildSeries() will append the live latest
            // sample, so nothing more to do here.
        } else if (ts.isEmpty()) {
            // Nothing to draw; store an empty cache entry to skip the
            // (cheap) readRange on the same sensor next tick.
            if (cacheEntry) {
                cacheEntry->times.clear();
                cacheEntry->values.clear();
                cacheEntry->keyTMin = (double)cacheTMinKey;
                cacheEntry->keyTMax = (double)cacheTMaxKey;
                cacheEntry->keyPixelWidth = effectivePixelWidth;
                cacheEntry->keyLatestTime = cacheLatestKey;
                cacheEntry->cachedMinValue = 0.0;
                cacheEntry->cachedMaxValue = 100.0;
                cacheEntry->valid = true;
            }
            m_series << s;
            continue;
        }

        // Compute the TRUE min/max inside the visible window before any
        // downsampling. This is what drives Y-axis auto-scaling. For long
        // windows the displayed values are per-bucket means, which would
        // otherwise flatten spikes; we use the LOD min/max arrays when
        // available, otherwise fall back to scanning the raw samples.
        // Skipped on cache hit because the cached s.minValue / s.maxValue
        // were restored along with the series.
        if (!cacheHit) {
            double rawMin = 1e9, rawMax = -1e9;
            if (longWindow && !lodMin.isEmpty()) {
                for (int i = 0; i < lodMin.size(); ++i) {
                    if (ts[i] < tMin || ts[i] > tMax)
                        continue;
                    rawMin = qMin(rawMin, lodMin[i]);
                    rawMax = qMax(rawMax, lodMax[i]);
                }
            } else {
                for (int i = 0; i < vs.size(); ++i) {
                    if (ts[i] < tMin || ts[i] > tMax)
                        continue;
                    rawMin = qMin(rawMin, vs[i]);
                    rawMax = qMax(rawMax, vs[i]);
                }
            }
            if (rawMin == 1e9) {
                s.minValue = 0.0;
                s.maxValue = 100.0;
            } else {
                s.minValue = rawMin;
                s.maxValue = rawMax;
            }
        }

        if (cacheHit) {
            // Series already populated from cache above; s.minValue /
            // s.maxValue were restored with it. Skip the downsample step so
            // we don't overwrite the cached aggregation with an empty one.
        } else if (ts.size() <= capPoints && !longWindow) {
            s.times = ts;
            s.values = vs;
        } else if (longWindow) {
            // 5 minutes and above: trend + peak preserving aggregation over
            // the per-second LOD (avg, min, max). Each pixel column emits
            // enter/exit anchors at the column average plus the true
            // (min, max) samples inside it, so spikes stay visible without
            // the curve collapsing to a sawtooth. The bucket grid is sized
            // from m_timeWindow (NOT the visible tMax - tMin) so the
            // auto-zoom / minSpan adjustments above do not rescale the grid
            // as data accumulates — that rescaling was the 30 min+ "every
            // curve re-samples and jumps" bug.
            downsampleLodToPixels(ts, lodAvg, lodMin, lodMax, tMin, tMax,
                                  m_timeWindow, effectivePixelWidth, s.times, s.values);
        } else {
            // Short window (< 5 min): use the existing min/max per pixel
            // column — at 15 s / 60 s windows each column already has very
            // few raw samples, so the extra peak-preservation is cheap and
            // visually worth it.
            downsampleToPixels(ts, vs, tMin, tMax, m_timeWindow, pixelWidth, s.times, s.values);
        }

        if (cacheEntry && !cacheHit) {
            // Remember the downsampled closed-bucket series. The still-open
            // LOD bucket is appended separately below on every tick (both
            // hit and miss paths), so we do NOT include it in the cache —
            // otherwise its (changing) min/max would poison the cache key.
            cacheEntry->times = s.times;
            cacheEntry->values = s.values;
            cacheEntry->keyTMin = (double)cacheTMinKey;
            cacheEntry->keyTMax = (double)cacheTMaxKey;
            cacheEntry->keyPixelWidth = effectivePixelWidth;
            cacheEntry->keyLatestTime = cacheLatestKey;
            cacheEntry->cachedMinValue = s.minValue;
            cacheEntry->cachedMaxValue = s.maxValue;
            cacheEntry->valid = true;
        }

        // Append the live, still-open LOD second bucket as a partial column
        // at the right edge. Runs on both cache paths: on miss we just
        // popped the open bucket out of the LOD arrays above; on hit we
        // re-fetch it cheaply via lodOpenBucket(). Either way the curve's
        // rightmost points track live 50 ms samples without re-running the
        // closed-bucket downsampler every tick.
        if (longWindow) {
            double oT, oA, oLo, oHi;
            if (m_model->lodOpenBucket(name, oT, oA, oLo, oHi)) {
                appendOpenLodBucket(oT, oA, oLo, oHi, sensorLatest,
                                    tMin, tMax, effectivePixelWidth,
                                    s.times, s.values);
                // Keep the Y-axis auto-scale in sync with sub-second spikes
                // that arrive after the closed-bucket cache was built.
                if (oLo < s.minValue) s.minValue = oLo;
                if (oHi > s.maxValue) s.maxValue = oHi;
            }
        }
        m_series << s;
    }
}

QRect ChartWidget::graphRect() const
{
    return rect().adjusted(MARGIN_LEFT, MARGIN_TOP, -MARGIN_RIGHT, -MARGIN_BOTTOM);
}

QPointF ChartWidget::mapToScreen(const QRect &r, double t, double v, double tMin, double tMax, double vMin, double vMax) const
{
    double x = r.left() + (tMax > tMin ? (t - tMin) / (tMax - tMin) : 0) * r.width();
    double y = r.bottom() - (vMax > vMin ? (v - vMin) / (vMax - vMin) : 0) * r.height();
    return QPointF(x, y);
}

void ChartWidget::drawGrid(QPainter &p, const QRect &rect, double tMin, double tMax, double vMin, double vMax)
{
    if (!m_gridEnabled)
        return;

    QColor gridColor = m_darkTheme ? QColor(51, 65, 85) : QColor(200, 200, 200);
    QColor fg = m_darkTheme ? Qt::white : Qt::black;

    p.setFont(QFont("Microsoft YaHei", 8));

    QPen gridPen(gridColor);
    gridPen.setStyle(Qt::DotLine);
    p.setPen(gridPen);

    int hLines = 5;
    for (int i = 0; i <= hLines; ++i) {
        double v = vMin + (vMax - vMin) * i / hLines;
        double y = rect.bottom() - (v - vMin) / (vMax - vMin) * rect.height();
        p.drawLine(QPointF(rect.left(), y), QPointF(rect.right(), y));
        p.setPen(QPen(fg));
        p.drawText(QRectF(rect.left() - 58, y - 7, 54, 14), Qt::AlignRight | Qt::AlignVCenter,
                   QString::number(v, 'f', (vMax - vMin) < 10 ? 1 : 0));
        p.setPen(gridPen);
    }

    int vLines = 6;
    double tSpan = tMax - tMin;
    for (int i = 0; i <= vLines; ++i) {
        double t = tMin + tSpan * i / vLines;
        double x = rect.left() + (tMax > tMin ? (t - tMin) / (tMax - tMin) : 0) * rect.width();
        p.drawLine(QPointF(x, rect.top()), QPointF(x, rect.bottom()));
        p.setPen(QPen(fg));
        p.drawText(QRectF(x - 36, rect.bottom() + 4, 72, 14), Qt::AlignHCenter | Qt::AlignTop,
                   formatTime(t));
        p.setPen(gridPen);
    }

    p.setPen(QPen(m_darkTheme ? QColor(100, 116, 139) : Qt::gray, 1));
    p.drawRect(rect);

    // Redraw the X-axis unit label with the active unit.
    p.setPen(fg);
    p.setFont(QFont("Microsoft YaHei", 9));
    p.drawText(QRectF(rect.left(), rect.bottom() + 28, rect.width(), 20), Qt::AlignCenter,
               QT_TR("Time") + " (" + (m_timeWindow >= 3600.0 ? QT_TR("Hours") : (m_timeWindow >= 60.0 ? QT_TR("Minutes") : QT_TR("Seconds"))) + ")");
}

void ChartWidget::drawSeries(QPainter &p, const QRect &rect, const Series &series, double tMin, double tMax, double vMin, double vMax)
{
    if (series.times.isEmpty())
        return;

    bool isSelected = (series.name == m_selectedSensor);
    QPen pen(series.color);
    pen.setWidth(isSelected ? 3 : 2);
    p.setPen(pen);
    p.setBrush(Qt::NoBrush);

    // Binary-search the first sample inside the visible window so we never
    // scan (let alone transform) points outside the window. Times are
    // chronological.
    int total = series.times.size();
    const double *times = series.times.constData();
    const double *values = series.values.constData();
    int lo = 0, hi = total;
    while (lo < hi) { int mid = (lo + hi) >> 1; if (times[mid] < tMin) lo = mid + 1; else hi = mid; }
    int first = lo;
    int last = first;
    while (last < total && times[last] <= tMax) ++last;
    int visibleCount = last - first;
    if (visibleCount <= 0)
        return;

    // The series has already been decimated by buildSeries() to at most
    // 2 * pixelWidth points for the visible window. Draw directly as a
    // polyline — no per-paint downsampling needed. The chart is already at
    // full visible resolution; no extra QPainterPath overhead.
    if (visibleCount == 1) {
        p.drawPoint(mapToScreen(rect, times[first], values[first], tMin, tMax, vMin, vMax));
    } else {
        QPointF *pts = new QPointF[visibleCount];
        for (int i = 0; i < visibleCount; ++i) {
            pts[i] = mapToScreen(rect, times[first + i], values[first + i], tMin, tMax, vMin, vMax);
        }
        p.drawPolyline(pts, visibleCount);
        delete[] pts;
    }

    // Highlight the latest visible point.
    int lastIdx = -1;
    for (int i = total - 1; i >= 0; --i) {
        if (series.times[i] >= tMin && series.times[i] <= tMax) {
            lastIdx = i;
            break;
        }
    }
    if (lastIdx >= 0) {
        QPointF last = mapToScreen(rect, series.times[lastIdx], series.values[lastIdx], tMin, tMax, vMin, vMax);
        p.setBrush(series.color);
        p.drawEllipse(last, isSelected ? 5.0 : 3.5, isSelected ? 5.0 : 3.5);
    }
}

void ChartWidget::drawCursor(QPainter &p, const QRect &rect, double tMin, double tMax, double vMin, double vMax)
{
    if (m_series.isEmpty())
        return;

    double t = tMin + (m_mousePos.x() - rect.left()) / double(rect.width()) * (tMax - tMin);
    if (t < tMin || t > tMax)
        return;

    QColor fg = m_darkTheme ? Qt::white : Qt::black;
    QPen cursorPen(m_darkTheme ? QColor(148, 163, 184) : QColor(80, 80, 80));
    cursorPen.setStyle(Qt::DashLine);
    p.setPen(cursorPen);
    p.drawLine(QPointF(m_mousePos.x(), rect.top()), QPointF(m_mousePos.x(), rect.bottom()));

    double nearestTime = 0, nearestValue = 0;
    QString nearestSensor = nearestSensorAt(m_mousePos, nearestTime, nearestValue, tMin, tMax, vMin, vMax);
    if (nearestSensor.isEmpty())
        return;

    QPointF pt = mapToScreen(rect, nearestTime, nearestValue, tMin, tMax, vMin, vMax);
    p.setBrush(Qt::white);
    p.setPen(QPen(fg));
    p.drawEllipse(pt, 5, 5);

    QString txt = QString("%1\n%2%3 @ %4").arg(nearestSensor)
        .arg(nearestValue, 0, 'f', 1).arg(m_unitSuffix)
        .arg(formatTime(nearestTime));
    QFontMetrics fm(p.font());
    int textW = qMax(fm.horizontalAdvance(txt.section('\n', 0, 0)) + 16, fm.horizontalAdvance(txt.section('\n', 1, 1)) + 16);
    int textH = fm.height() * 2 + 16;
    QRectF textRect(pt.x() + 10, pt.y() - 10, textW, textH);
    if (textRect.right() > rect.right())
        textRect.moveLeft(pt.x() - textW - 10);
    if (textRect.bottom() > rect.bottom())
        textRect.moveTop(pt.y() - textH - 10);
    if (textRect.left() < rect.left())
        textRect.moveLeft(rect.left() + 4);

    p.setBrush(QBrush(m_darkTheme ? QColor(30, 41, 59) : QColor(255, 255, 220)));
    p.drawRect(textRect);
    p.setPen(fg);
    p.drawText(textRect, Qt::AlignLeft | Qt::AlignVCenter, txt);

    emit pointHovered(nearestSensor, nearestTime, nearestValue);
}

QString ChartWidget::formatTime(double t) const
{
    if (m_timeWindow >= 3600.0) {
        int h = int(t / 3600.0);
        int m = int((t - h * 3600.0) / 60.0) % 60;
        return QStringLiteral("%1:%2").arg(h).arg(m, 2, 10, QChar('0'));
    }
    if (m_timeWindow >= 60.0) {
        return QString::number(t / 60.0, 'f', 1) + "m";
    }
    return QString::number(t, 'f', 0) + "s";
}

QColor ChartWidget::defaultSensorColor(int index) const
{
    static const QList<QColor> colors = {
        QColor(239, 68, 68),  QColor(59, 130, 246),  QColor(16, 185, 129),
        QColor(245, 158, 11), QColor(139, 92, 246), QColor(236, 72, 153),
        QColor(6, 182, 212),  QColor(99, 102, 241), QColor(234, 179, 8),
        QColor(168, 85, 247), QColor(20, 184, 166), QColor(34, 197, 94),
        QColor(251, 146, 60), QColor(56, 189, 248), QColor(250, 204, 21),
        QColor(192, 38, 211), QColor(132, 204, 22), QColor(59, 7, 100),
        QColor(2, 132, 199),  QColor(190, 24, 93)
    };
    if (index < 0 || index >= colors.size())
        return colors[qAbs(index) % colors.size()];
    return colors[index];
}

// Pick a deterministic color from the palette based on the sensor's position
// in the model's COMPLETE, alphabetically-sorted sensor list — NOT its index
// in the (changing) visible list. Because the model list and its order are
// independent of which sensors are currently shown, each sensor keeps the
// same color when other sensors are hidden/shown, so the curve, the Sensor
// List icon, and the statistics table always agree. Sorting makes the
// assignment independent of detection order and guarantees distinct colors
// for distinct names (until the palette wraps around).
QColor ChartWidget::stableColorForName(const QString &name) const
{
    static const QList<QColor> colors = {
        QColor(239, 68, 68),  QColor(59, 130, 246),  QColor(16, 185, 129),
        QColor(245, 158, 11), QColor(139, 92, 246),  QColor(236, 72, 153),
        QColor(6, 182, 212),  QColor(99, 102, 241),  QColor(234, 179, 8),
        QColor(168, 85, 247), QColor(20, 184, 166),  QColor(34, 197, 94),
        QColor(251, 146, 60), QColor(56, 189, 248),  QColor(250, 204, 21),
        QColor(192, 38, 211), QColor(132, 204, 22),  QColor(59, 7, 100),
        QColor(2, 132, 199),  QColor(190, 24, 93)
    };
    int idx = m_allSensorNames.indexOf(name);
    if (idx < 0 && m_model) {
        // Fallback: use the model's sorted sensor list (works once data has
        // arrived even if setAllSensorNames was not called).
        QStringList all = m_model->sensorNames();  // QMap keys: sorted
        idx = all.indexOf(name);
    }
    if (idx < 0) {
        // Sensor unknown yet (e.g. first populateSensorList call before any
        // data arrived). Fall back to a stable name-based hash so the color
        // still does not depend on the visible list ordering.
        idx = int(qHash(name) % colors.size());
    }
    return colors[idx % colors.size()];
}

int ChartWidget::seriesIndexForName(const QString &name) const
{
    for (int i = 0; i < m_visibleSensors.size(); ++i) {
        if (m_visibleSensors[i] == name)
            return i;
    }
    return 0;
}

double ChartWidget::lastTime() const
{
    double t = 0;
    if (m_model) {
        for (const QString &name : m_visibleSensors) {
            t = qMax(t, m_model->latestTime(name));
        }
    }
    return t;
}

