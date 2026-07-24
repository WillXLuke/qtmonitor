#ifndef MARQUEELABEL_H
#define MARQUEELABEL_H

#include <QWidget>
#include <QTimer>

class MarqueeLabel : public QWidget
{
    Q_OBJECT
public:
    explicit MarqueeLabel(const QString &text = QString(), QWidget *parent = nullptr);
    void setText(const QString &text);
    QString text() const { return m_text; }
    void setSpeed(int pxPerStep); // pixels per step, default 1
    void setStepInterval(int ms); // default 30 ms

protected:
    void paintEvent(QPaintEvent *) override;
    void resizeEvent(QResizeEvent *) override;
    void showEvent(QShowEvent *) override;
    void hideEvent(QHideEvent *) override;
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

private:
    void updateOffset();
    QString m_text;
    int m_textWidth = 0;
    int m_offset = 0;
    int m_speed = 1;
    int m_gap = 32; // gap between repeated text copies
    QTimer *m_timer = nullptr;
};

#endif // MARQUEELABEL_H
