/*
 * TuneKnob.cpp - a tuning knob for the Front Panel layout (see TuneKnob.h)
 */
#include "TuneKnob.h"
#include "Theme.h"

#include <QPainter>
#include <QMouseEvent>
#include <QWheelEvent>
#include <QKeyEvent>
#include <QtMath>

static const double DETENT_DEGREES = 15.0;


TuneKnob::TuneKnob(QWidget *parent) : QWidget(parent), angle(0.0), lastAngle(0.0), pending(0.0)
{
    setFocusPolicy(Qt::WheelFocus);
    setCursor(Qt::OpenHandCursor);
    setToolTip("Tune: drag round, use the mouse wheel, or the arrow keys");
    setAccessibleName("Tuning knob");
}


double TuneKnob::angleAt(const QPointF &p) const
{
    QPointF c = rect().center();
    // 0 at the top, increasing clockwise
    return qRadiansToDegrees(qAtan2(p.x() - c.x(), c.y() - p.y()));
}


void TuneKnob::rotate(double degrees)
{
    int detents;

    angle = std::fmod(angle + degrees + 360.0, 360.0);
    pending += degrees;
    detents = (int)(pending / DETENT_DEGREES);
    if (detents != 0)
    {
        pending -= detents * DETENT_DEGREES;
        emit turned(detents);
    }
    update();
}


void TuneKnob::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton)
    {
        lastAngle = angleAt(event->position());
        setCursor(Qt::ClosedHandCursor);
    }
}


void TuneKnob::mouseMoveEvent(QMouseEvent *event)
{
    double a, d;

    if (!(event->buttons() & Qt::LeftButton))
    {
        setCursor(Qt::OpenHandCursor);
        return;
    }
    a = angleAt(event->position());
    d = a - lastAngle;
    if (d > 180.0) d -= 360.0;          // crossing the top
    if (d < -180.0) d += 360.0;
    lastAngle = a;
    rotate(d);
}


void TuneKnob::wheelEvent(QWheelEvent *event)
{
    int notches = event->angleDelta().y() / 120;

    if (notches != 0)
        rotate(notches * DETENT_DEGREES);
    event->accept();
}


void TuneKnob::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Right || event->key() == Qt::Key_Up)
        rotate(DETENT_DEGREES);
    else if (event->key() == Qt::Key_Left || event->key() == Qt::Key_Down)
        rotate(-DETENT_DEGREES);
    else
        QWidget::keyPressEvent(event);
}


void TuneKnob::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    int side = qMin(width(), height()) - 4;
    QRectF body((width() - side) / 2.0, (height() - side) / 2.0, side, side);
    QRadialGradient g(body.center() - QPointF(side * 0.15, side * 0.2), side * 0.75);
    double r = side * 0.36;
    double rad = qDegreesToRadians(angle);
    QPointF dot(body.center().x() + r * qSin(rad), body.center().y() - r * qCos(rad));

    p.setRenderHint(QPainter::Antialiasing);
    // shadow, body, rim
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0, 0, 0, 70));
    p.drawEllipse(body.translated(0, 3));
    g.setColorAt(0.0, QColor("#5B5750"));
    g.setColorAt(0.7, QColor("#24221F"));
    g.setColorAt(1.0, QColor("#1A1917"));
    p.setBrush(g);
    p.setPen(QPen(QColor(255, 255, 255, 40), 1));
    p.drawEllipse(body);
    // grip ring
    p.setPen(QPen(QColor(255, 255, 255, 25), 1));
    p.setBrush(Qt::NoBrush);
    p.drawEllipse(body.adjusted(side * 0.12, side * 0.12, -side * 0.12, -side * 0.12));
    // indicator in the theme's cursor colour (amber in Front Panel)
    p.setPen(Qt::NoPen);
    p.setBrush(Theme::colors().cursor);
    p.drawEllipse(dot, side * 0.055, side * 0.055);
    if (hasFocus())
    {
        p.setPen(QPen(Theme::colors().cursor, 1, Qt::DotLine));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(body.adjusted(-1, -1, 1, 1));
    }
}
