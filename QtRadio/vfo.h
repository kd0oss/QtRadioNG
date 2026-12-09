#ifndef VFO_H
#define VFO_H


#include <QtCore>

#include <QFrame>

#include <QWheelEvent>
#include <QBasicTimer>
#include <QSettings>
#include "Band.h"

namespace Ui {
    class vfo;
}

class QLabel;
class QComboBox;
class QSlider;
class QToolButton;
class QAbstractButton;
class QPushButton;

// The VFO's widgets, for layouts that arrange them differently (Front Panel)
struct VfoParts
{
    QFrame *display;                    // the digit display (frame_2)
    QList<QLabel *> rowA, rowB;         // MHz . kHz , Hz labels of VFO A and B
    QList<QWidget *> stepMarks;         // the step marks under the digits
    QPushButton *vfoA, *vfoB, *aToB, *bToA, *exch, *rit, *scanDn, *scanUp;
    QToolButton *up, *down;
    QList<QAbstractButton *> bands;     // band buttons in band order
    QLabel *selectedLabel, *ritValue;
    QComboBox *receiver;
    QSlider *ritSlider;
    QList<QWidget *> lines;             // separator lines of the classic layout
};

class vfo : public QFrame
{
    Q_OBJECT

public:
    explicit vfo(QWidget *parent = 0);
    ~vfo();

    void readSettings(QSettings* settings);
    void writeSettings(QSettings* settings);
    void setFrequency(int freq); //Displays "freq" on current vfo according to ptt state
    void checkBandBtn(int band);
    void setBandFrequency(long long f) {bandFrequency = f;}
    void pttChange(bool pttState);
    VfoParts parts(void);
    QString stepText(void) const;

public slots:
    void on_pBtnvfoA_clicked();  // moved from private for rigctl
    void on_pBtnvfoB_clicked();
    void refocus(); // returns focus to vfo frame after clicking subrx
    void setSelectedReceiver(QString);
    void resetSelectedReceiver(void);
    void changeReceiver(int);
    void setCurrentReceiver(int);
    void knobTurned(int detents);   // tuning knob: detents > 0 tune up by the step
    void nextStep(void);            // cycle the step, 1 Hz ... 1 MHz

signals:
    void sendVfoFreq(int freq);
    void sendTxFreq(int freq, bool ptt);
    void setFreq(int freq, bool ptt);
    void frequencyChanged(long long freq);
    void frequencyMoved(int, int);
    void bandBtnClicked(int band);
    void rightBandClick();
    void getBandFrequency();
    void vfoStepBtnClicked(int direction);
    void receiverChanged(int);
    void stepChanged(QString step);

protected:
    bool eventFilter(QObject *obj, QEvent *event);

private slots:
    void btnGrpClicked(int);
    void on_pBtnScanDn_clicked();
    void on_pBtnScanUp_clicked();
    void on_pBtnExch_clicked();
    void on_pBtnAtoB_clicked();
    void on_pBtnBtoA_clicked();
    void processRIT(int);
    void on_pBtnRIT_clicked();
    void on_toolBtnUp_clicked();
    void on_toolBtnDn_clicked();
    void press(); // Powermate pressed
    void release(); // Powermate released
    void increase(int n); // Powermate increased
    void decrease(int n); // Powermate decreased
    void receiverChangedSlot(int);

private:
    Ui::vfo *ui;
    void keyPressEvent( QKeyEvent * event);
    void vfohotkey(QString cmd);
    int vfohotstep;
    int curstep;
    void setStepMark();
    QSettings *settings;
    QBasicTimer timer;
    void writeA(long long);
    void writeB(long long);
    void vfoEnabled(bool setA, bool setB);
    void setVfoBtnColour();
    void timerEvent(QTimerEvent *event);
    long long readA();
    long long readB();
    int digitBase(QLabel *label);
    int digitAt(QLabel *label, int x);
    void digitRightClick(int digit);
    void digitWheel(int digit, int angleDeltaY);
    bool ptt; // ptt on = true, ptt off = false
    char selectedVFO; //'A', 'B', 'S' to indicate which vfo state.
    long long bandFrequency; //A copy of band.currentFrequency & updated by emit getbandFrequency
    enum BandData
        {
            bDat_mem00,
            bDat_mem01,
            bDat_mem02,
            bDat_mem03,
            bDat_cFreq,
            bDat_fqmin,
            bDat_fqmax,
            bDat_modee,
            bDat_filtH,
            bDat_filtL,
            bDat_index
        };
};

#endif // VFO_H
