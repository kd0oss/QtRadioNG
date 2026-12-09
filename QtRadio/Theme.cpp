/*
 * Theme.cpp - selectable look for QtRadio (see Theme.h)
 */
#include "Theme.h"

#include <QApplication>
#include <QFile>
#include <QStyle>
#include <QStyleFactory>

static const int LUT_SIZE = 1024;

// The waterfall map QtRadio always used (waterfallObject::calculatePixel),
// sampled into a table: black, blue, cyan, green, yellow, red, magenta, pink.
static uint classicWaterfall(float percent)
{
    int R, G, B;

    if (percent < (2.0f/9.0f))
    {
        float lp = percent / (2.0f/9.0f);
        R = 0; G = 0; B = (int)(lp*255);
    }
    else if (percent < (3.0f/9.0f))
    {
        float lp = (percent - 2.0f/9.0f) / (1.0f/9.0f);
        R = 0; G = (int)(lp*255); B = 255;
    }
    else if (percent < (4.0f/9.0f))
    {
        float lp = (percent - 3.0f/9.0f) / (1.0f/9.0f);
        R = 0; G = 255; B = (int)((1.0f-lp)*255);
    }
    else if (percent < (5.0f/9.0f))
    {
        float lp = (percent - 4.0f/9.0f) / (1.0f/9.0f);
        R = (int)(lp*255); G = 255; B = 0;
    }
    else if (percent < (7.0f/9.0f))
    {
        float lp = (percent - 5.0f/9.0f) / (2.0f/9.0f);
        R = 255; G = (int)((1.0f-lp)*255); B = 0;
    }
    else if (percent < (8.0f/9.0f))
    {
        float lp = (percent - 7.0f/9.0f) / (1.0f/9.0f);
        R = 255; G = 0; B = (int)(lp*255);
    }
    else
    {
        float lp = (percent - 8.0f/9.0f) / (1.0f/9.0f);
        R = (int)((0.75f + 0.25f*(1.0f-lp))*255.0f); G = (int)(lp*255.0f*0.5f); B = 255;
    }
    return (255u << 24) + ((uint)R << 16) + ((uint)G << 8) + (uint)B;
}

// A waterfall map through evenly spaced colour stops.
static QVector<uint> gradientLut(const QVector<QColor> &stops)
{
    QVector<uint> lut(LUT_SIZE);

    for (int i = 0; i < LUT_SIZE; i++)
    {
        float pos = (float)i / (LUT_SIZE - 1) * (stops.size() - 1);
        int k = qMin((int)pos, (int)stops.size() - 2);
        float f = pos - k;
        const QColor &a = stops[k];
        const QColor &b = stops[k + 1];
        int r = (int)(a.red() + (b.red() - a.red()) * f);
        int g = (int)(a.green() + (b.green() - a.green()) * f);
        int bl = (int)(a.blue() + (b.blue() - a.blue()) * f);
        lut[i] = qRgb(r, g, bl);
    }
    return lut;
}

static QPalette themePalette(QColor window, QColor base, QColor button, QColor text, QColor muted, QColor accent,
                             QColor accentText, QColor frame)
{
    QPalette p;

    // frame edges (QFrame boxes, lines) are drawn with these roles
    p.setColor(QPalette::Light, frame);
    p.setColor(QPalette::Midlight, frame);
    p.setColor(QPalette::Mid, frame);
    p.setColor(QPalette::Dark, frame);
    p.setColor(QPalette::Shadow, frame);

    p.setColor(QPalette::Window, window);
    p.setColor(QPalette::WindowText, text);
    p.setColor(QPalette::Base, base);
    p.setColor(QPalette::AlternateBase, button);
    p.setColor(QPalette::ToolTipBase, base);
    p.setColor(QPalette::ToolTipText, text);
    p.setColor(QPalette::Text, text);
    p.setColor(QPalette::Button, button);
    p.setColor(QPalette::ButtonText, text);
    p.setColor(QPalette::BrightText, accent);
    p.setColor(QPalette::Highlight, accent);
    p.setColor(QPalette::HighlightedText, accentText);
    p.setColor(QPalette::PlaceholderText, muted);
    p.setColor(QPalette::Disabled, QPalette::WindowText, muted);
    p.setColor(QPalette::Disabled, QPalette::Text, muted);
    p.setColor(QPalette::Disabled, QPalette::ButtonText, muted);
    return p;
}


Theme *Theme::instance(void)
{
    static Theme *theme = nullptr;

    if (theme == nullptr)
        theme = new Theme();
    return theme;
}


Theme::Theme(void)
{
    originalStyle = qApp->style()->name();
    originalPalette = qApp->palette();
    QPalette pal;
    bool fusion;
    build("classic", current, pal, fusion);
    currentName = "classic";
}


QStringList Theme::ids(void) const
{
    return QStringList() << "classic" << "night" << "frontpanel" << "workspace";
}


QString Theme::title(const QString &id) const
{
    if (id == "night") return "Night Shift";
    if (id == "frontpanel") return "Front Panel";
    if (id == "workspace") return "Workspace";
    return "Classic";
}


void Theme::build(const QString &id, ThemeColors &c, QPalette &pal, bool &fusion) const
{
    if (id == "night")
    {
        fusion = true;
        pal = themePalette(QColor("#0F1216"), QColor("#171B21"), QColor("#20262E"), QColor("#E6E9EE"),
                           QColor("#7D8794"), QColor("#F5A524"), QColor("#1A1206"), QColor("#2E3540"));
        c.panTop = QColor("#0B0E12"); c.panBottom = QColor("#142130");
        c.trace = QColor("#5EE6D8"); c.grid = QColor(120, 140, 160, 70);
        c.scaleText = QColor("#8F98A5"); c.freqText = QColor("#AEB6C2");
        c.filter = QColor(245, 165, 36, 110); c.notch = QColor(111, 211, 199, 160);
        c.cursor = QColor("#F5A524"); c.limit = QColor("#FF6B6B");
        c.wfBelow = QColor("#0B0E12"); c.wfAbove = QColor("#FFF3D6");
        c.wfLut = gradientLut({ QColor("#0B0E12"), QColor("#10304A"), QColor("#1F6F8B"), QColor("#2BC4B6"),
                                QColor("#F5A524"), QColor("#FFE7A8") });
        c.meterBar = true;
        c.meterBg = QColor("#171B21"); c.meterScale = QColor("#8F98A5"); c.meterOver = QColor("#F5A524");
        c.meterNeedle = QColor("#3DD68C"); c.meterText = QColor("#E6E9EE"); c.meterBarOff = QColor("#262C35");
        c.meterFace = false; c.meterEdge = c.meterScale; c.meterMuted = c.meterScale;
    }
    else if (id == "frontpanel")
    {
        fusion = true;
        pal = themePalette(QColor("#D9D5CE"), QColor("#F7F4EF"), QColor("#EDEAE4"), QColor("#22201C"),
                           QColor("#8A847B"), QColor("#7A3B00"), QColor("#FFF6E8"), QColor("#A8A197"));
        c.panTop = QColor("#11161A"); c.panBottom = QColor("#13263A");
        c.trace = QColor("#9BE37A"); c.grid = QColor(150, 170, 150, 60);
        c.scaleText = QColor("#9AA39B"); c.freqText = QColor("#B8C2B9");
        c.filter = QColor(243, 180, 74, 100); c.notch = QColor(155, 227, 122, 150);
        c.cursor = QColor("#F3B44A"); c.limit = QColor("#E5534B");
        c.wfBelow = QColor("#0C141D"); c.wfAbove = QColor("#FFF1C7");
        c.wfLut = gradientLut({ QColor("#0C141D"), QColor("#13263A"), QColor("#2F6B3A"), QColor("#9BE37A"),
                                QColor("#F3B44A"), QColor("#FFF1C7") });
        c.meterBar = false;
        c.meterBg = QColor("#FBF7EC"); c.meterScale = QColor("#22201C"); c.meterOver = QColor("#B3261E");
        c.meterNeedle = QColor("#22201C"); c.meterText = QColor("#22201C"); c.meterBarOff = QColor("#D9D5CE");
        c.meterFace = true; c.meterEdge = QColor("#B9B3AA"); c.meterMuted = QColor("#55504A");
    }
    else if (id == "workspace")
    {
        fusion = true;
        pal = themePalette(QColor("#F4F6F9"), QColor("#FFFFFF"), QColor("#FFFFFF"), QColor("#111827"),
                           QColor("#8A94A3"), QColor("#1D4ED8"), QColor("#FFFFFF"), QColor("#D5DBE4"));
        c.panTop = QColor("#0E1726"); c.panBottom = QColor("#1E3A5F");
        c.trace = QColor("#BFDBFE"); c.grid = QColor(147, 197, 253, 55);
        c.scaleText = QColor("#9FB3CF"); c.freqText = QColor("#C9D6EA");
        c.filter = QColor(96, 165, 250, 100); c.notch = QColor(253, 186, 116, 150);
        c.cursor = QColor("#93C5FD"); c.limit = QColor("#F87171");
        c.wfBelow = QColor("#0E1726"); c.wfAbove = QColor("#FFF7ED");
        c.wfLut = gradientLut({ QColor("#0E1726"), QColor("#1E3A5F"), QColor("#2563EB"), QColor("#60A5FA"),
                                QColor("#FDE68A"), QColor("#FDBA74") });
        c.meterBar = true;
        c.meterBg = QColor("#FFFFFF"); c.meterScale = QColor("#5B6472"); c.meterOver = QColor("#C2410C");
        c.meterNeedle = QColor("#1D4ED8"); c.meterText = QColor("#111827"); c.meterBarOff = QColor("#DCE3EE");
        c.meterFace = false; c.meterEdge = c.meterScale; c.meterMuted = c.meterScale;
    }
    else    // classic: exactly the colours QtRadio always drew with
    {
        fusion = false;
        pal = originalPalette;
        c.panTop = QColor(Qt::black); c.panBottom = QColor(Qt::gray);
        c.trace = QColor(Qt::yellow); c.grid = QColor(255, 255, 255, 128);
        c.scaleText = QColor(Qt::green); c.freqText = QColor(Qt::lightGray);
        c.filter = QColor(Qt::gray); c.notch = QColor(Qt::green);
        c.cursor = QColor(Qt::red); c.limit = QColor(Qt::red);
        c.wfBelow = QColor(Qt::black); c.wfAbove = QColor(255, 255, 0);
        c.wfLut.resize(LUT_SIZE);
        for (int i = 0; i < LUT_SIZE; i++)
            c.wfLut[i] = classicWaterfall((float)i / (LUT_SIZE - 1));
        c.meterBar = false;
        c.meterBg = QColor(Qt::white); c.meterScale = QColor(Qt::black); c.meterOver = QColor(Qt::red);
        c.meterNeedle = QColor(Qt::blue); c.meterText = QColor(Qt::black); c.meterBarOff = QColor(Qt::lightGray);
        c.meterFace = false; c.meterEdge = c.meterScale; c.meterMuted = c.meterScale;
    }
}


void Theme::apply(const QString &requested)
{
    QString id = ids().contains(requested) ? requested : QString("classic");
    QPalette pal;
    bool fusion = false;
    ThemeColors c;

    build(id, c, pal, fusion);

    QStyle *style = QStyleFactory::create(fusion ? QString("Fusion") : originalStyle);
    if (style != nullptr)
        qApp->setStyle(style);
    qApp->setPalette(pal);

    QFile qss(QString(":/themes/%1.qss").arg(id));
    QString sheet;
    if (qss.open(QIODevice::ReadOnly | QIODevice::Text))
        sheet = QString::fromUtf8(qss.readAll());
    qApp->setStyleSheet(sheet);

    current = c;
    currentName = id;
    emit changed();
}
