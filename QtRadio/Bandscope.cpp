#include "Bandscope.h"
#include "ui_Bandscope.h"
#include "Connection.h"
#include "Theme.h"

#include <QDebug>
#include <cmath>

Bandscope::Bandscope(SpectrumConnection *pConn, QWidget *parent):QFrame(parent), ui(new Ui::Bandscope)
{
    qDebug() << "Bandscope";
    ui->setupUi(this);

 //   resize(512, 100);
    isConnected = false;
    connection = new WidebandConnection();

    QObject::connect(connection, &WidebandConnection::bandscopeBuffer, this, &Bandscope::bandscopeBuffer);
    QObject::connect(connection, &WidebandConnection::bsConnected, this, &Bandscope::connected);

    bandscopeHigh = 0;
    bandscopeLow = -140;

    // Hermes: real ADC samples, 0 - 61.44 MHz.  Other radios call setSpan().
    spanStart = 0.0;
    spanWidth = 61440000.0;
    markerHz = -1.0;
    requested = 0;

    qDebug("Spec Port: %d", DSPSERVER_BASE_PORT);
    host = pConn->server;
    port = DSPSERVER_BASE_PORT + 30;
}


Bandscope::~Bandscope()
{
    connection->disconnect();
    delete connection;
    delete ui;
}


void Bandscope::closeEvent(QCloseEvent* event)
{
    disconnect();
    emit closeBandScope();
}


void Bandscope::resizeEvent(QResizeEvent *event)
{
    updateBandscope();
}


void Bandscope::connect()
{
    qDebug("BS width: %d", width());
    connection->connect(host, port);
}


// dspserver sends 512 points or more, and QtRadio takes up to 1920: a
// narrower bandscope (such as the one built into the Front Panel layout) or
// a wider one gets them scaled to its width
int Bandscope::requestWidth(void) const
{
    return qBound(512, width(), 1920);
}


void Bandscope::disconnect()
{
    disconnected();
    connection->disconnect();
}


void Bandscope::paintEvent(QPaintEvent*)
{
    QPainter painter(this);

    const ThemeColors &t = Theme::colors();     // as the panadapter
    QLinearGradient gradient(0, 0, 0, height());
    gradient.setColorAt(0, t.panTop);
    gradient.setColorAt(1, t.panBottom);
    painter.setPen(Qt::NoPen);
    painter.setBrush(gradient);
    painter.drawRect(0, 0, width(), height());

    // plot the vertical frequency lines: the widest 1, 2 or 5 step giving at least 5 lines
    double base = pow(10.0, floor(log10(spanWidth / 5.0)));
    double step = base;
    if (spanWidth / (base * 5.0) >= 5.0)
        step = base * 5.0;
    else
        if (spanWidth / (base * 2.0) >= 5.0)
            step = base * 2.0;
    int decimals = (step >= 1000000.0) ? 0 : (step >= 100000.0 ? 1 : (step >= 10000.0 ? 2 : 3));

    QFont labels = painter.font();
    labels.setPixelSize(10);
    painter.setFont(labels);
    for (double f = ceil(spanStart / step) * step; f <= spanStart + spanWidth; f += step)
    {
        int x = (int)((f - spanStart) / spanWidth * width());
        if (f <= 0.0 || x <= 0 || x >= width())
            continue;
        painter.setOpacity(0.7);
        painter.setPen(QPen(t.grid, 1, Qt::DotLine));
        painter.drawLine(x, 0, x, height());

        painter.setOpacity(1.0);
        painter.setPen(QPen(t.scaleText, 1));
        painter.drawText(x + 2, height() - 2, QString::number(f / 1000000.0, 'f', decimals));
    }

    // receiver frequency
    if (markerHz >= spanStart && markerHz <= spanStart + spanWidth)
    {
        int x = (int)((markerHz - spanStart) / spanWidth * width());
        painter.setOpacity(0.8);
        painter.setPen(QPen(t.cursor, 1));
        painter.drawLine(x, 0, x, height());
    }

    // plot Spectrum
    painter.setOpacity(1.0);
    painter.setPen(QPen(t.trace, 1));
    if (plot.count() == width())
    {
        painter.drawPolyline(plot.constData(),plot.count());
    }

}


void Bandscope::setSpan(double startHz, double spanHz)
{
    if (spanHz <= 0.0)
        return;
    spanStart = startHz;
    spanWidth = spanHz;
    update();
} // end setSpan


void Bandscope::setMarker(double hz)
{
    markerHz = hz;
    update();
} // end setMarker


void Bandscope::connected()
{
    QByteArray command;

    qDebug("Connected:  BS width: %d  Radio Id: %d", width(), (char)radio_id);
    command.clear();
    command.append((char)rfstream);
    command.append((char)STARTBANDSCOPE);
    command.append((char)radio_id);
    requested = requestWidth();
    command.append(QString("%1").arg(requested).toUtf8());
    isConnected = true;
    connection->sendCommand(command);
}


void Bandscope::disconnected()
{
    QByteArray command;

    command.clear();
    command.append((char)rfstream);
    command.append((char)STOPBANDSCOPE);
    command.append((char)radio_id);
    connection->sendCommand(command);
    isConnected = false;
    qDebug() << "bandscope disabled";
}


void Bandscope::updateBandscope()
{
    QByteArray command;

    if (!isConnected) return;
    if (requestWidth() == requested) return;    // e.g. narrower than 512 and still is
    qDebug("Resize:  BS width: %d", width());
    requested = requestWidth();
    command.clear();
    command.append((char)rfstream);
    command.append((char)UPDATEBANDSCOPE);
    command.append((char)radio_id);
    command.append(QString("%1").arg(requested).toUtf8());
    connection->sendCommand(command);
}


void Bandscope::bandscopeBuffer(SPECTRUM spec)
{
    // spec.length points (what was asked for) onto width() pixels; where
    // several points share a pixel the strongest is drawn
    int w = width();

    if (spec.length > 0 && w > 0 && spec.length == requested)
    {
        double scale = (double)height() / (double)(bandscopeHigh - bandscopeLow);
        plot.clear();
        for (int x = 0; x < w; x++)
        {
            int first = (int)((long long)x * spec.length / w);
            int last = qMax(first, (int)((long long)(x + 1) * spec.length / w) - 1);
            int peak = 255;
            for (int k = first; k <= last && k < spec.length; k++)
                peak = qMin(peak, (int)(spec.samples[k] & 0xFF));     // sample = -dBm
            plot << QPoint(x, (int)floor(((double)bandscopeHigh + peak) * scale));
        }
        repaint();
    }
    connection->freeBuffers(spec);
}
