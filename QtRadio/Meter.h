#ifndef METER_H
#define METER_H

#include <QDebug>
#include <QImage>
#include <QPainter>

#define SIGMETER 0
#define SWRMETER 1
#define POWMETER 2

// IARU S-meter standard: S9 = -73 dBm below 30 MHz, -93 dBm above, 6 dB per S-unit
#define SMETER_VHF_HZ       30000000LL
#define SMETER_VHF_OFFSET   20

class Meter {
public:
    Meter(QString title, short mtype);
    ~Meter();
    void drawScale(void);   // redraw in the current theme (Theme::changed)
    short getType(void) const { return type; }
    QImage getImage(float meter0, float meter1, float meter2);
    void setVhf(bool on);   // S-unit scale for VHF/UHF (S9 = -93 dBm)

private:
    QImage* image;
    int x,y;
    int type;
    bool vhf;
    int dxmin,dymin,dxmax,dymax;
    QString strDbm;

    QString meterTitle;
    void drawBarScale(QPainter &painter);
    void drawBar(QPainter &painter, double scalePos);
    void drawFace(QPainter &painter);
    void drawFaceReading(QPainter &painter, float meter0, float meter1, float meter2);
    double faceAngle(double value) const;
    float swrOf(float forward, float reverse) const;
    void calculateLine(int dbm, double minRadius, double maxRadius);
    void calculateNeedle(int dbm, double minRadius, double maxRadius);
};

#endif // METER_H
