#include "marqueelabel.h"
#include <QPainter>
#include <QFontMetrics>
#include <QPaintEvent>

MarqueeLabel::MarqueeLabel(const QString &text, QWidget *parent)
    : QWidget(parent)
    , m_text(text)
{
    m_timer = new QTimer(this);
    connect(m_timer, &QTimer::timeout, this, [this]() { updateOffset(); });
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setAttribute(Qt::WA_TransparentForMouseEvents, true);
    setText(text);
}

void MarqueeLabel::setText(const QString &text)
{
    m_text = text;
    QFontMetrics fm(font());
    m_textWidth = fm.horizontalAdvance(m_text);
    m_offset = 0;
    update();
}

void MarqueeLabel::setSpeed(int pxPerStep)
{
    m_speed = qMax(1, pxPerStep);
}

void MarqueeLabel::setStepInterval(int ms)
{
    if (m_timer) m_timer->setInterval(qMax(10, ms));
}

void MarqueeLabel::updateOffset()
{
    if (m_textWidth <= 0) return;
    m_offset += m_speed;
    int cycle = m_textWidth + m_gap;
    if (m_offset >= cycle)
        m_offset = 0;
    update();
}

QSize MarqueeLabel::sizeHint() const
{
    QFontMetrics fm(font());
    return QSize(m_textWidth + m_gap, fm.height() + 4);
}

QSize MarqueeLabel::minimumSizeHint() const
{
    QFontMetrics fm(font());
    return QSize(0, fm.height() + 4);
}

void MarqueeLabel::paintEvent(QPaintEvent *)
{
    if (m_text.isEmpty()) return;
    Q_UNUSED(QFontMetrics(font()).height());
    QPainter p(this);
    p.setPen(palette().color(foregroundRole()));
    p.setFont(font());

    // If text fits, just left-align it.
    if (m_textWidth <= width()) {
        p.drawText(0, 0, width(), height(), Qt::AlignVCenter | Qt::AlignLeft, m_text);
        return;
    }

    // Draw scrolling text, repeated for seamless looping.
    int x = -m_offset;
    int cycle = m_textWidth + m_gap;
    while (x < width()) {
        p.drawText(x, 0, m_textWidth, height(), Qt::AlignVCenter | Qt::AlignLeft, m_text);
        x += cycle;
    }
}

void MarqueeLabel::resizeEvent(QResizeEvent *)
{
    if (m_textWidth > width() && m_timer && !m_timer->isActive())
        m_timer->start(30);
    else if (m_textWidth <= width() && m_timer && m_timer->isActive())
        m_timer->stop();
}

void MarqueeLabel::showEvent(QShowEvent *)
{
    if (m_textWidth > width() && m_timer)
        m_timer->start(30);
}

void MarqueeLabel::hideEvent(QHideEvent *)
{
    if (m_timer)
        m_timer->stop();
}
