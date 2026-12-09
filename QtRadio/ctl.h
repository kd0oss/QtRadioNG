/* File:   ctl.h
 * Author: Graeme Jury, ZL2APV
 *
 * Created on 16 September 2011, 17:34
 */

/* Copyright (C)
* 2011 - Graeme Jury, ZL2APV
* This program is free software; you can redistribute it and/or
* modify it under the terms of the GNU General Public License
* as published by the Free Software Foundation; either version 2
* of the License, or (at your option) any later version.
*
* This program is distributed in the hope that it will be useful,
* but WITHOUT ANY WARRANTY; without even the implied warranty of
* MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
* GNU General Public License for more details.
*
* You should have received a copy of the GNU General Public License
* along with this program; if not, write to the Free Software
* Foundation, Inc., 59 Temple Place - Suite 330, Boston, MA  02111-1307, USA.
*
*/

#ifndef CTL_H
#define CTL_H

#include <QtCore>
#include <QProgressBar>

#include <QFrame>

namespace Ui {
    class Ctl;
}

class QPushButton;
class QSlider;
class QLabel;

// The control panel's widgets, for layouts that arrange them differently
struct CtlParts
{
    QPushButton *mox, *master, *mute;
    QSlider *audio, *speaker;           // audio stream gain, speaker gain
    QLabel *audioLabel, *speakerLabel;
    QProgressBar *level;
    QWidget *buttonBox;                 // the box that held MOX and Main
};

class Ctl : public QFrame
{
    Q_OBJECT

public:
    explicit Ctl(QWidget *parent = 0);
    ~Ctl();
    void clearMoxBtn();
    void RigCtlTX(bool rigctlptt);
    int audioGain;
    int spkGain;
    void loadSettings(QSettings* settings);
    void saveSettings(QSettings* settings);
    CtlParts parts(void);

    QProgressBar *micBar;

signals:
    void pttChange(int caller, bool ptt);//0 = MOX, 1 = Tune, 2 = VOX, 3 = Extern H'ware
    void masterBtnClicked(void);
    void audioMuted(bool);  // KD0OSS
    void audioGainChanged(void); // KD0OSS
    void audioGainInitalized(int); // KD0OSS
    void spkGainChanged(qreal); // KD0OSS
    void spkGainInitalized(int); // KD0OSS
    void setAudioMuted(bool); // KD0OSS

public slots:
    void update_mic_level(qreal level);
    void HideTX(bool cantx);

private slots:
    void on_btnMox_clicked(bool checked);
    void on_btnMaster_clicked(void);
    void on_btnMute_clicked(bool checked); // KD0OSS
    void on_audioSlider_valueChanged(int value); // KD0OSS
    void on_SpkrAudioSlider_valueChanged(int value); // KD0OSS
    void setAudioSlider(int); // KD0OSS
    void setSpkSlider(int); // KD0OSS
    void setAudioMute(bool); // KD0OSS

private:
    Ui::Ctl *ui;
    int moxPwr;
    bool ptt;
};

#endif // CTL_H
