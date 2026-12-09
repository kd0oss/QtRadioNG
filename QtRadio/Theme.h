/*
 * Theme.h - selectable look for QtRadio
 *
 * A theme is a Qt style sheet (themes/<id>.qss, built in as a resource) plus
 * the colours of what QtRadio draws itself: the panadapters, the waterfall
 * and the S-meter, which style sheets cannot reach. "classic" is the look
 * QtRadio always had; the others follow the mockups Night Shift, Front Panel
 * and Workspace.
 */
#ifndef THEME_H
#define THEME_H

#include <QObject>
#include <QColor>
#include <QPalette>
#include <QString>
#include <QStringList>
#include <QVector>

struct ThemeColors
{
    // panadapter (RX and TX)
    QColor panTop, panBottom;       // background gradient
    QColor trace;                   // spectrum line
    QColor grid;                    // dBm and frequency lines
    QColor scaleText;               // dBm labels
    QColor freqText;                // frequency labels
    QColor filter;                  // passband (drawn at 50% opacity)
    QColor notch;                   // notch filters
    QColor cursor;                  // tuning cursor
    QColor limit;                   // band edges and squelch line

    // waterfall: below the low level, above the high level, and the map in between
    QColor wfBelow, wfAbove;
    QVector<uint> wfLut;            // 1024 ARGB entries, low to high

    // S-meter / power meter
    bool meterBar;                  // bar graph instead of the analog needle
    QColor meterBg, meterScale, meterOver, meterNeedle, meterText;
    QColor meterBarOff;             // unlit bar segments
    bool meterFace;                 // large analog face with an S-unit/dB readout row
    QColor meterEdge, meterMuted;   // face: card border, band label
};

class Theme : public QObject
{
    Q_OBJECT

public:
    static Theme *instance(void);
    static const ThemeColors &colors(void) { return instance()->current; }

    QStringList ids(void) const;
    QString title(const QString &id) const;
    // the window layout a theme uses: "frontpanel" or "classic"
    QString layout(const QString &id) const { return id == "frontpanel" ? "frontpanel" : "classic"; }
    QString currentId(void) const { return currentName; }
    void apply(const QString &id);       // unknown ids fall back to "classic"

signals:
    void changed(void);

private:
    Theme(void);
    void build(const QString &id, ThemeColors &c, QPalette &pal, bool &fusion) const;

    ThemeColors current;
    QString currentName;
    QString originalStyle;               // the platform style, restored by "classic"
    QPalette originalPalette;
};

#endif // THEME_H
