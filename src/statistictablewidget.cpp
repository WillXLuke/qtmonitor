#include "statistictablewidget.h"
#include "translationmanager.h"
#include <QHeaderView>
#include <QWheelEvent>
#include <QFont>
#include <QPainter>
#include <QStyledItemDelegate>
#include <algorithm>

class ColorSwatchDelegate : public QStyledItemDelegate
{
public:
    explicit ColorSwatchDelegate(QObject *parent = nullptr)
        : QStyledItemDelegate(parent)
    {}

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        QStyledItemDelegate::paint(painter, option, index);
        QColor c = index.data(Qt::UserRole).value<QColor>();
        if (!c.isValid())
            c = QColor(120, 120, 120);

        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        QRect r = option.rect.adjusted(6, 4, -6, -4);
        painter->setBrush(c);
        painter->setPen(QPen(c.darker(140), 1));
        painter->drawRoundedRect(r, 4, 4);
        painter->restore();
    }

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        Q_UNUSED(index);
        return option.rect.size().expandedTo(QSize(40, 20));
    }
};

StatisticTableWidget::StatisticTableWidget(QWidget *parent)
    : QTableWidget(parent)
{
    setColumnCount(6);
    QStringList headers = {QT_TR("Color"), QT_TR("Sensor"), QT_TR("Current"), QT_TR("Min"), QT_TR("Max"), QT_TR("Avg")};
    setHorizontalHeaderLabels(headers);
    horizontalHeader()->setStretchLastSection(false);
    horizontalHeader()->setSectionResizeMode(0, QHeaderView::Fixed);
    horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    horizontalHeader()->setSectionResizeMode(2, QHeaderView::Fixed);
    horizontalHeader()->setSectionResizeMode(3, QHeaderView::Fixed);
    horizontalHeader()->setSectionResizeMode(4, QHeaderView::Fixed);
    horizontalHeader()->setSectionResizeMode(5, QHeaderView::Fixed);
    setEditTriggers(QAbstractItemView::NoEditTriggers);
    setSelectionBehavior(QAbstractItemView::SelectRows);
    setShowGrid(true);
    setAlternatingRowColors(true);

    // Use a custom delegate to draw the color swatch for each sensor.
    setItemDelegateForColumn(0, new ColorSwatchDelegate(this));
    setColumnWidth(0, 44);   // wide enough for a visible color swatch
    int colWidth = 80;
    setColumnWidth(2, colWidth);
    setColumnWidth(3, colWidth);
    setColumnWidth(4, colWidth);
    setColumnWidth(5, colWidth);

    verticalHeader()->setDefaultSectionSize(20);
    verticalHeader()->setVisible(false);

    // Make sure the color cells render with the expected row height even when
    // the delegate decides its own size.
    setStyleSheet("QTableWidget::item { padding: 2px; border-radius: 3px; }");
}

void StatisticTableWidget::setTemperatureModel(TemperatureModel *model)
{
    m_model = model;
}

void StatisticTableWidget::setUnit(const QString &unit)
{
    m_unit = unit;
}

void StatisticTableWidget::setTimeWindowSeconds(int seconds)
{
    m_timeWindowSeconds = seconds;
}

void StatisticTableWidget::setSensorColors(const QMap<QString, QColor> &colors)
{
    m_sensorColors = colors;
}

void StatisticTableWidget::refresh()
{
    if (!m_model) return;
    QStringList names = m_model->sensorNames();
    const double latest = m_model->latestTimeAny();
    const double tMin = (m_timeWindowSeconds <= 0) ? 0.0 : (latest - m_timeWindowSeconds);
    const double tMax = latest;
    const QString unit = " " + m_unit;

    // Suspend repaints + layout while we mutate the table. Without this,
    // every setItem() call can trigger cell-size recalculation and a repaint,
    // which compounds on every 50 ms tick and is the dominant cost when a
    // new sensor appears or a large value forces a column resize.
    const bool wasUpdates = updatesEnabled();
    setUpdatesEnabled(false);

    // Grow the row count if needed; never shrink mid-refresh (that would
    // delete items we want to reuse). Shrink happens only when the sensor
    // list actually changed (tracked by m_knownSensorCount).
    if (names.size() > rowCount())
        setRowCount(names.size());

    for (int i = 0; i < names.size(); ++i) {
        const QString &name = names[i];

        double current = 0.0, minV = 0.0, maxV = 0.0, avgV = 0.0;
        m_model->windowStats(name, tMin, tMax, current, minV, maxV, avgV);

        const QColor c = m_sensorColors.value(name, QColor(120, 120, 120));

        // Reuse existing items where possible. Allocating a fresh
        // QTableWidgetItem for every cell on every tick was the main
        // contributor to UI hitches under 50 ms refresh.
        auto ensureItem = [&](int row, int col) -> QTableWidgetItem * {
            QTableWidgetItem *it = item(row, col);
            if (!it) {
                it = new QTableWidgetItem();
                setItem(row, col, it);
            }
            return it;
        };

        QTableWidgetItem *colorItem = ensureItem(i, 0);
        colorItem->setFlags(Qt::ItemIsEnabled);
        colorItem->setBackground(QBrush(c));
        colorItem->setData(Qt::UserRole, c);
        colorItem->setSizeHint(QSize(44, 22));

        QTableWidgetItem *sensorItem = ensureItem(i, 1);
        sensorItem->setText(name);
        sensorItem->setTextAlignment(Qt::AlignLeft | Qt::AlignVCenter);

        auto setNum = [&](int col, double v) {
            QTableWidgetItem *it = ensureItem(i, col);
            it->setText(QString::number(v, 'f', 2) + unit);
            it->setTextAlignment(Qt::AlignCenter);
        };
        setNum(2, current);
        setNum(3, minV);
        setNum(4, maxV);
        setNum(5, avgV);
    }

    // Hide any leftover rows from a previous, larger sensor set. We can't
    // setRowCount(smaller) without deleting items we just reused above, so
    // hide them instead — cheap and reversible.
    for (int r = names.size(); r < rowCount(); ++r)
        setRowHidden(r, true);
    for (int r = 0; r < names.size(); ++r)
        setRowHidden(r, false);

    // Only recompute column widths when the sensor list changed (or first
    // paint). Doing this on every refresh was the second major cost —
    // resizeColumnToContents scans every cell.
    if (names.size() != m_knownSensorCount) {
        m_knownSensorCount = names.size();
        resizeColumnToContents(1);
        const int w = columnWidth(2);
        for (int c = 2; c <= 5; ++c) setColumnWidth(c, w);
    }

    setUpdatesEnabled(wasUpdates);
}

void StatisticTableWidget::retranslateHeaders()
{
    QStringList headers = {QT_TR("Color"), QT_TR("Sensor"), QT_TR("Current"), QT_TR("Min"), QT_TR("Max"), QT_TR("Avg")};
    setHorizontalHeaderLabels(headers);
}

void StatisticTableWidget::wheelEvent(QWheelEvent *event)
{
    if (event->modifiers() & Qt::ControlModifier) {
        QFont f = font();
        if (event->angleDelta().y() > 0) {
            f.setPointSizeF(f.pointSizeF() + 1.0);
        } else {
            f.setPointSizeF(qMax(6.0, f.pointSizeF() - 1.0));
        }
        setFont(f);
        event->accept();
        return;
    }
    QTableWidget::wheelEvent(event);
}