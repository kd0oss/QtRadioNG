#include "smeter.h"
#include "Theme.h"
#include "Panadapter.h"
#include "UI.h"


sMeter::sMeter(QWidget* parent) : QFrame(parent)
{
    sMeterMain = new Meter("Main Rx", SIGMETER);
    meter0 = -121;
    // redraw the scale in the new colours or style (UI swaps sMeterMain
    // between the S-meter and the power meter, so use the current one)
    connect(Theme::instance(), &Theme::changed, this, [this]()
    {
        sMeterMain->drawScale();
        update();
    });
}

sMeter::~sMeter()
{

}

void sMeter::paintEvent(QPaintEvent*)
{
//qDebug() << "smeter.cpp - Meter value is equal to " << meter_dbm;
//return;
    // Draw the Main Rx S-Meter
    QPainter painter(this);
    QImage image = sMeterMain->getImage(meter0, meter1, meter2);  ////////// remove submeter
    if (!Theme::colors().meterFace)
    {
        painter.drawImage(4, 3, image);
        return;
    }
    // the Front Panel face is centred, and shrunk if the frame is smaller
    // (the classic layout before QtRadio restarts into the Front Panel one)
    QRect r = contentsRect();
    if (image.width() > r.width() || image.height() > r.height())
        image = image.scaled(r.size(), Qt::KeepAspectRatio, Qt::SmoothTransformation);
    painter.drawImage(r.x() + (r.width() - image.width()) / 2, r.y() + (r.height() - image.height()) / 2, image);
}
