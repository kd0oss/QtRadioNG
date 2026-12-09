#include <math.h>
#include <string.h>
#include "Meter.h"
#include "calc.h"
#include "Theme.h"

#define CENTER_X 75
#define CENTER_Y 85

// Front Panel face: a cream card with a wide arc, the needle pivot near the
// bottom and a readout row (S-units, band, dBm) under the arc
#define FACE_W      224
#define FACE_H      146
#define PIV_X       112.0
#define PIV_Y       110.0
#define FACE_R      84.0            // arc radius
#define FACE_MIN    -85.0           // arc ends, degrees from vertical
#define FACE_MAX    85.0
#define S9_ANGLE    18.0
#define PWR_MAX     200.0           // watts at the right end of the power arc
#define PWR_RED     100.0           // red zone starts here

Meter::Meter(QString title, short mtype)
{
    vhf = false;
    type = mtype;
    meterTitle = title;
    image = new QImage(150, 105, QImage::Format_ARGB32);
    drawScale();
}


Meter::~Meter()
{
    delete image;
}


// Redraw the fixed part of the meter in the current theme's colours and
// style (analog needle or bar graph); called again when the theme changes.
void Meter::drawScale(void)
{
    const ThemeColors &t = Theme::colors();
    QString title = meterTitle;

    // the face is larger than the classic meter, so the image follows the theme
    QSize want = t.meterFace ? QSize(FACE_W, FACE_H) : QSize(150, 105);
    if (image->size() != want)
    {
        delete image;
        image = new QImage(want, QImage::Format_ARGB32);
    }
    if (t.meterFace)
    {
        image->fill(Qt::transparent);
        QPainter painter(image);
        drawFace(painter);
        return;
    }

    image->fill(t.meterBg);
    QPainter painter(image);
    painter.setFont(QFont("Arial", 8));
    if (t.meterBar)
    {
        drawBarScale(painter);
        painter.setPen(t.meterOver);
        painter.drawText(0, 0, image->width(), image->height(), Qt::AlignTop, title);
        return;
    }
    if (type == SIGMETER)
    {
        painter.setPen(QPen(t.meterOver, 1));
        painter.drawArc(5, 15, 140, 140, -260*16, -60*16);

        painter.setPen(QPen(t.meterScale, 1));
        painter.drawArc(5, 15, 140, 140, -212*16, -48*16);

        // put in the markers
        painter.setPen(t.meterScale);
        calculateLine(-121, 60, 75); // 1
        painter.drawLine(dxmin, dymin, dxmax, dymax);
        painter.drawText(dxmax-5, dymax,"1");
        calculateLine(-115, 65, 70); // 2
        painter.drawLine(dxmin, dymin, dxmax, dymax);
        calculateLine(-109, 60, 75); // 3
        painter.drawLine(dxmin, dymin, dxmax, dymax);
        painter.drawText(dxmax-5, dymax,"3");
        calculateLine(-103, 65, 70); // 4
        painter.drawLine(dxmin, dymin, dxmax, dymax);
        calculateLine(-97, 65, 70); // 5
        painter.drawLine(dxmin, dymin, dxmax, dymax);
        calculateLine(-91, 60, 75); // 6
        painter.drawLine(dxmin, dymin, dxmax, dymax);
        painter.drawText(dxmax-5, dymax,"6");
        calculateLine(-85, 65, 70); // 7
        painter.drawLine(dxmin, dymin, dxmax, dymax);
        calculateLine(-79, 65, 70); // 8
        painter.drawLine(dxmin, dymin, dxmax, dymax);
        calculateLine(-73, 60, 75); // 9
        painter.drawLine(dxmin, dymin, dxmax, dymax);
        painter.drawText(dxmax-5, dymax,"9");

        painter.setPen(t.meterOver);
        calculateLine(-53, 60, 75); // +20
        painter.drawLine(dxmin, dymin, dxmax, dymax);
        painter.drawText(dxmax-5, dymax,"+20");
        calculateLine(-33, 60, 75); // +40
        painter.drawLine(dxmin, dymin, dxmax, dymax);
        painter.drawText(dxmax-5, dymax,"+40");
        calculateLine(-13, 60, 75); // +60
        painter.drawLine(dxmin, dymin, dxmax, dymax);
        painter.drawText(dxmax-5, dymax,"+60");
    }

    if (type == POWMETER)
    {
        Calc calc;

        painter.setPen(QPen(t.meterOver, 1));
        painter.drawArc(5, 15, 140, 140, -300*16, -20*16);

        painter.setPen(QPen(t.meterScale, 1));
        painter.drawArc(5, 15, 140, 140, -212*16, -88*16);


        // put in the markers
        painter.setPen(t.meterScale);
        calculateLine(-121, 60, 75); // 0
        painter.drawLine(dxmin, dymin, dxmax, dymax);
        painter.drawText(dxmax-5, dymax,"0");
        calculateLine(calc.WattsTodBm(.025)*2.5-121, 60, 75); // 0.25
        painter.drawLine(dxmin, dymin, dxmax, dymax);
        painter.drawText(dxmax-5, dymax,".25");
        calculateLine(calc.WattsTodBm(.1)*2.5-121, 60, 75); // 1
        painter.drawLine(dxmin, dymin, dxmax, dymax);
        painter.drawText(dxmax-5, dymax,"1");
        calculateLine(calc.WattsTodBm(.2)*2.5-121, 60, 75); // 2
        painter.drawLine(dxmin, dymin, dxmax, dymax);
        painter.drawText(dxmax-5, dymax,"2");
        calculateLine(calc.WattsTodBm(.3)*2.5-121, 65, 70); // 3
        painter.drawLine(dxmin, dymin, dxmax, dymax);
    //    painter.drawText(dxmax-5, dymax,"3");
        calculateLine(calc.WattsTodBm(.5)*2.5-121, 60, 75); // 5
        painter.drawLine(dxmin, dymin, dxmax, dymax);
        painter.drawText(dxmax-5, dymax,"5");
        calculateLine(calc.WattsTodBm(1.0)*2.5-121, 60, 75); // 10
        painter.drawLine(dxmin, dymin, dxmax, dymax);
        painter.drawText(dxmax-5, dymax,"10");
        calculateLine(calc.WattsTodBm(2.0)*2.5-121, 60, 75); // 20
        painter.drawLine(dxmin, dymin, dxmax, dymax);
        painter.drawText(dxmax-5, dymax,"20");
        calculateLine(calc.WattsTodBm(3.0)*2.5-121, 65, 70); // 30
        painter.drawLine(dxmin, dymin, dxmax, dymax);
        calculateLine(calc.WattsTodBm(4.0)*2.5-121, 65, 70); // 40
        painter.drawLine(dxmin, dymin, dxmax, dymax);
        calculateLine(calc.WattsTodBm(5.0)*2.5-121, 60, 75); // 50
        painter.drawLine(dxmin, dymin, dxmax, dymax);
        painter.drawText(dxmax-5, dymax,"50");
        calculateLine(calc.WattsTodBm(6.0)*2.5-121, 65, 70); // 60
        painter.drawLine(dxmin, dymin, dxmax, dymax);

        calculateLine(calc.WattsTodBm(7.0)*2.5-121, 65, 70); // 70
        painter.drawLine(dxmin, dymin, dxmax, dymax);

        painter.setPen(t.meterOver);
        calculateLine(calc.WattsTodBm(8.0)*2.5-121, 60, 75); // 80
   //     painter.drawLine(dxmin, dymin, dxmax, dymax);
   //     painter.drawText(dxmax-5, dymax,"80");
        calculateLine(calc.WattsTodBm(9.0)*2.5-121, 65, 70); // 90
   //     painter.drawLine(dxmin, dymin, dxmax, dymax);
        calculateLine(calc.WattsTodBm(10.0)*2.5-121, 60, 75); // 100
        painter.drawLine(dxmin, dymin, dxmax, dymax);
        painter.drawText(dxmax-5, dymax,"100");
        calculateLine(calc.WattsTodBm(18.0)*2.5-121, 60, 75); // 180
        painter.drawLine(dxmin, dymin, dxmax, dymax);
        painter.drawText(dxmax-5, dymax,"180");
    }

    painter.drawText(0, 0, image->width(), image->height(), Qt::AlignTop, title);
}


// Bar style: the same scale as the needle, laid out straight. Positions use
// the needle's dB scale (-121 = left end, -13 = right end, 1 dB per step).
#define BAR_X0      8
#define BAR_W       134
#define BAR_Y       38
#define BAR_H       16
#define BAR_SEGS    27              // 4 dB each
#define SCALE_LO    -121.0
#define SCALE_SPAN  108.0
#define S9_POS      -73.0

static int barX(double scalePos)
{
    double f = (scalePos - SCALE_LO) / SCALE_SPAN;

    if (f < 0.0) f = 0.0;
    if (f > 1.0) f = 1.0;
    return BAR_X0 + (int)(f * BAR_W);
}


void Meter::drawBarScale(QPainter &painter)
{
    const ThemeColors &t = Theme::colors();
    Calc calc;
    struct Mark { double pos; const char *label; bool over; };
    static const Mark sig[] = { {-121, "1", false}, {-109, "3", false}, {-97, "5", false}, {-85, "7", false},
                                {-73, "9", false}, {-53, "+20", true}, {-33, "+40", true}, {-13, "+60", true} };
    static const double pw[] = { 0.1, 0.5, 1.0, 2.0, 5.0, 10.0 };
    static const char *pwLabel[] = { "1", "5", "10", "20", "50", "100" };

    for (int k = 0; k < BAR_SEGS; k++)
    {
        int x0 = BAR_X0 + k * BAR_W / BAR_SEGS;
        int x1 = BAR_X0 + (k + 1) * BAR_W / BAR_SEGS - 1;
        painter.fillRect(x0, BAR_Y, x1 - x0, BAR_H, t.meterBarOff);
    }
    if (type == POWMETER)
    {
        for (int k = 0; k < 6; k++)
        {
            int x = barX(calc.WattsTodBm(pw[k]) * 2.5 - 121);
            painter.setPen(k >= 5 ? t.meterOver : t.meterScale);
            painter.drawLine(x, BAR_Y + BAR_H + 2, x, BAR_Y + BAR_H + 5);
            painter.drawText(x - 10, BAR_Y + BAR_H + 6, 20, 12, Qt::AlignHCenter | Qt::AlignTop, pwLabel[k]);
        }
        return;
    }
    for (const Mark &m : sig)
    {
        int x = barX(m.pos);
        painter.setPen(m.over ? t.meterOver : t.meterScale);
        painter.drawLine(x, BAR_Y + BAR_H + 2, x, BAR_Y + BAR_H + 5);
        painter.drawText(x - 12, BAR_Y + BAR_H + 6, 24, 12, Qt::AlignHCenter | Qt::AlignTop, m.label);
    }
}


// Light the bar up to scalePos (the needle's dB scale); past S9 in the over colour.
void Meter::drawBar(QPainter &painter, double scalePos)
{
    const ThemeColors &t = Theme::colors();

    for (int k = 0; k < BAR_SEGS; k++)
    {
        double segStart = SCALE_LO + k * SCALE_SPAN / BAR_SEGS;
        if (segStart >= scalePos)
            break;
        int x0 = BAR_X0 + k * BAR_W / BAR_SEGS;
        int x1 = BAR_X0 + (k + 1) * BAR_W / BAR_SEGS - 1;
        painter.fillRect(x0, BAR_Y, x1 - x0, BAR_H, (type == SIGMETER && segStart >= S9_POS) ? t.meterOver : t.meterNeedle);
    }
}


// ---- Front Panel face -------------------------------------------------------

static QPointF facePoint(double degrees, double radius)
{
    double a = degrees * (3.14159265358979323846 / 180.0);

    return QPointF(PIV_X + radius * sin(a), PIV_Y - radius * cos(a));
}


static QFont faceFont(int pixels, bool bold)
{
    QFont f("DejaVu Sans Mono");

    f.setStyleHint(QFont::TypeWriter);
    f.setPixelSize(pixels);
    f.setBold(bold);
    return f;
}


// Needle angle for a reading. S-meter: HF-equivalent dBm (S1..S9 at 1.875
// degrees per dB, above S9 at 1.25 degrees per dB, as a real meter crowds the
// dB-over marks). Power meter: watts on a square-root scale.
double Meter::faceAngle(double value) const
{
    double a;

    if (type == POWMETER)
    {
        double w = value < 0.0 ? 0.0 : (value > PWR_MAX ? PWR_MAX : value);
        a = FACE_MIN + (FACE_MAX - FACE_MIN) * sqrt(w / PWR_MAX);
    }
    else if (value <= S9_POS)
        a = S9_ANGLE + (value - S9_POS) * 1.875;
    else
        a = S9_ANGLE + (value - S9_POS) * 1.25;
    if (a < FACE_MIN) a = FACE_MIN;
    if (a > FACE_MAX) a = FACE_MAX;
    return a;
}


void Meter::drawFace(QPainter &painter)
{
    const ThemeColors &t = Theme::colors();
    struct Mark { double value; const char *label; };
    static const Mark sig[] = { {-121, "1"}, {-115, nullptr}, {-109, "3"}, {-103, nullptr}, {-97, "5"},
                                {-91, nullptr}, {-85, "7"}, {-79, nullptr}, {-73, "9"}, {-63, nullptr},
                                {-53, "+20"}, {-43, nullptr}, {-33, "+40"}, {-23, nullptr} };
    static const Mark pwr[] = { {0, "0"}, {5, nullptr}, {10, "10"}, {25, "25"}, {50, "50"}, {75, nullptr},
                                {100, "100"}, {150, "150"}, {200, nullptr} };
    const Mark *marks = (type == POWMETER) ? pwr : sig;
    int count = (type == POWMETER) ? (int)(sizeof(pwr) / sizeof(pwr[0])) : (int)(sizeof(sig) / sizeof(sig[0]));
    double redFrom = (type == POWMETER) ? faceAngle(PWR_RED) : S9_ANGLE;
    QRectF arc(PIV_X - FACE_R, PIV_Y - FACE_R, 2 * FACE_R, 2 * FACE_R);

    painter.setRenderHint(QPainter::Antialiasing);

    // card
    painter.setPen(QPen(t.meterEdge, 1));
    painter.setBrush(t.meterBg);
    painter.drawRoundedRect(QRectF(0.5, 0.5, FACE_W - 1, FACE_H - 1), 10, 10);
    painter.setBrush(Qt::NoBrush);

    // arc: dark up to S9 (or the power red zone), red and heavier after it.
    // Qt arcs count from 3 o'clock, anticlockwise, in 1/16 degree.
    painter.setPen(QPen(t.meterScale, 2, Qt::SolidLine, Qt::FlatCap));
    painter.drawArc(arc, (int)((90.0 - FACE_MIN) * 16), (int)(-(redFrom - FACE_MIN) * 16));
    painter.setPen(QPen(t.meterOver, 3, Qt::SolidLine, Qt::FlatCap));
    painter.drawArc(arc, (int)((90.0 - redFrom) * 16), (int)(-(FACE_MAX - redFrom) * 16));

    // ticks outside the arc, labels beyond them
    painter.setFont(faceFont(10, false));
    for (int k = 0; k < count; k++)
    {
        const Mark &m = marks[k];
        double a = faceAngle(m.value);
        bool over = a >= redFrom - 0.01;
        QColor c = over ? t.meterOver : t.meterScale;

        painter.setPen(QPen(c, m.label ? 1.5 : 1.0));
        painter.drawLine(facePoint(a, FACE_R + 1), facePoint(a, FACE_R + (m.label ? 9 : 5)));
        if (m.label)
        {
            // wide labels sit further out on the sides so they clear the ticks
            double extra = 3.5 * strlen(m.label) * fabs(sin(a * 3.14159265358979323846 / 180.0));
            QPointF p = facePoint(a, FACE_R + 17 + extra);
            painter.setPen(c);
            int w = painter.fontMetrics().horizontalAdvance(m.label) + 2;
            double x = p.x() - w / 2.0;
            if (x + w > FACE_W - 5)
                x = FACE_W - 5 - w;         // keep it on the card
            if (x < 5)
                x = 5;
            painter.drawText(QRectF(x, p.y() - 7, w, 14), Qt::AlignCenter, m.label);
        }
    }
}


float Meter::swrOf(float forward, float reverse) const
{
    // reflection coefficient rho = sqrt(Pr/Pf): SWR = (1 + rho) / (1 - rho).
    // With no RF show 0.0; reverse >= forward (rho >= 1) is shown as 99.9.
    float swr = 0.0f;

    if (forward > 0.0f)
    {
        float rho = (reverse > 0.0f) ? sqrtf(reverse / forward) : 0.0f;
        swr = (rho < 1.0f) ? (1.0f + rho) / (1.0f - rho) : 99.9f;
        if (swr > 99.9f)
            swr = 99.9f;
    }
    return swr;
}


// Needle, hub and the readout row: "S9+4   HF   -69 dBm" (or SWR, TX, watts).
void Meter::drawFaceReading(QPainter &painter, float meter0, float meter1, float meter2)
{
    const ThemeColors &t = Theme::colors();
    QString left, middle, right;
    double a;

    if (type == POWMETER)
    {
        a = faceAngle(meter1);
        left = QString("SWR %1").arg(swrOf(meter1, meter2), 0, 'f', 1);
        middle = "TX";
        right = QString("%1 W").arg(meter1, 0, 'f', 1);
    }
    else
    {
        // the scale is HF (S9 = -73 dBm); above 30 MHz S9 is -93 dBm
        double hf = meter0 + (vhf ? SMETER_VHF_OFFSET : 0);
        a = faceAngle(hf);
        if (hf > S9_POS)
            left = QString("S9+%1").arg((int)lround(hf - S9_POS));
        else
        {
            int s = (int)floor((hf + 127.0) / 6.0);
            left = QString("S%1").arg(s < 0 ? 0 : (s > 9 ? 9 : s));
        }
        middle = vhf ? "VHF" : "HF";
        right = QString("%1 dBm").arg((int)meter0).replace('-', QChar(0x2212));
    }

    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(t.meterNeedle, 2, Qt::SolidLine, Qt::RoundCap));
    painter.drawLine(QPointF(PIV_X, PIV_Y), facePoint(a, FACE_R + 2));
    painter.setPen(Qt::NoPen);
    painter.setBrush(t.meterNeedle);
    painter.drawEllipse(QPointF(PIV_X, PIV_Y), 6, 6);

    QRectF row(12, FACE_H - 24, FACE_W - 24, 18);
    painter.setFont(faceFont(12, false));
    painter.setPen(t.meterText);
    painter.drawText(row, Qt::AlignLeft | Qt::AlignVCenter, left);
    painter.drawText(row, Qt::AlignRight | Qt::AlignVCenter, right);
    painter.setPen(t.meterMuted);
    painter.drawText(row, Qt::AlignHCenter | Qt::AlignVCenter, middle);
}


void Meter::calculateLine(int dbm, double minRadius, double maxRadius)
{
    double degrees = -121-(dbm+121);
    double radians = degrees*(3.14159265358979323846/180.0);
    double sine   = sin(radians);
    double cosine = cos(radians);

    dxmin = CENTER_X + (int)(minRadius * sine);
    dymin = CENTER_Y + (int)(minRadius * cosine);

    dxmax = CENTER_X + (int)(maxRadius * sine);
    dymax = CENTER_Y + (int)(maxRadius * cosine);

}


void Meter::setVhf(bool on)
{
    vhf = on;
}


void Meter::calculateNeedle(int dbm, double minRadius, double maxRadius)
{
    Calc calc;
    double degrees;

    if (type == POWMETER)
        degrees = -121-(((calc.WattsTodBm((float)(dbm/10.0)))*2.5-121)+121);
    else
    {
        // the scale is drawn for HF (S9 = -73 dBm); above 30 MHz S9 is
        // -93 dBm, so the same reading sits 20 dB (3.3 S-units) higher
        if (vhf)
            dbm += SMETER_VHF_OFFSET;
        degrees = -121-(dbm+121);
    }
//    qDebug("dbm: %2.2f", ((calc.WattsTodBm((float)(dbm/10.0)))*2.5-121)+121);
    if (degrees > -121) degrees = -121;
    double radians = degrees*(3.14159265358979323846/180.0);
    double sine   = sin(radians);
    double cosine = cos(radians);

    dxmin = CENTER_X + (int)(minRadius * sine);
    dymin = CENTER_Y + (int)(minRadius * cosine);

    dxmax = CENTER_X + (int)(maxRadius * sine);
    dymax = CENTER_Y + (int)(maxRadius * cosine);

}


QImage Meter::getImage(float meter0, float meter1, float meter2)
{
    Calc calc;
    QImage qImage(*image);
    QPainter painter(&qImage);
    const ThemeColors &t = Theme::colors();

    if (t.meterFace)
    {
        drawFaceReading(painter, meter0, meter1, meter2);
        return qImage;
    }

    painter.setPen(t.meterNeedle);

    if (t.meterBar)
    {
        if (type == POWMETER)
            drawBar(painter, meter1 > 0.0f ? calc.WattsTodBm(meter1 / 10.0f) * 2.5 - 121 : SCALE_LO);
        else
            drawBar(painter, meter0 + (vhf ? SMETER_VHF_OFFSET : 0));
    }

    if (type == POWMETER)
    {
//        qDebug("F: %2.2f  R: %2.2f", meter1, meter2);
//        calculateNeedle(calc.PAPower((meter0 & 0xff00) >> 8),0,75);
        if (!t.meterBar)
        {
            calculateNeedle((int)(meter1), 0, 75);
            painter.drawLine(dxmin, dymin, dxmax, dymax);
        }
        painter.setPen(t.meterText);
        // meter1 = forward, meter2 = reverse power (watts)
        float swr = swrOf(meter1, meter2);
        strDbm = QString("%1 SWR  %2 W").arg(swr, 0, 'f', 1).arg(meter1, 2, 'f', 1);
        QRectF r1(image->width()-133, image->height()-15, 105, 20);
        painter.drawText(r1, Qt::AlignRight, strDbm);
    }
    else
    {
        if (!t.meterBar)
        {
            calculateNeedle((int)meter0, 0, 75);
            painter.drawLine(dxmin, dymin, dxmax, dymax);
        }
        painter.setPen(t.meterText);
        painter.setBackground(QBrush(t.meterBg));
        strDbm = QString("%1 dBm").arg((int)meter0);
        QRectF r1(image->width()-150, image->height()-15, 105, 20);
        painter.drawText(r1, Qt::AlignRight, strDbm);
    }

    return qImage;
}
