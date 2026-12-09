/*
 * TuneKnob.h - a tuning knob for the Front Panel layout
 *
 * Turn it by dragging round its centre or with the mouse wheel; it reports
 * detents (one per 15 degrees, or per wheel notch), positive clockwise.
 */
#ifndef TUNEKNOB_H
#define TUNEKNOB_H

#include <QWidget>

class TuneKnob : public QWidget
{
    Q_OBJECT

public:
    explicit TuneKnob(QWidget *parent = nullptr);
    QSize sizeHint(void) const override { return QSize(112, 112); }
    QSize minimumSizeHint(void) const override { return QSize(72, 72); }

signals:
    void turned(int detents);

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;

private:
    double angleAt(const QPointF &p) const;
    void rotate(double degrees);

    double angle;       // indicator angle, degrees clockwise from the top
    double lastAngle;   // pointer angle at the last mouse event
    double pending;     // degrees turned but not yet reported
};

#endif // TUNEKNOB_H
