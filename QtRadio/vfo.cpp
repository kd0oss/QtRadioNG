/* File:   vfo.cpp
 * Author: Graeme Jury, ZL2APV
 *
 * Created on 21 August 2011, 20:00
 *
 * Griffin Powermate Vfo Knob support
 * added by Oliver Goldenstein, DL6KBG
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
#include "vfo.h"
#include "ui_vfo.h"
#include <QDebug>
#include <QKeyEvent>
#include <QStyle>
#include <QWheelEvent>
#include <QMouseEvent>
#include <QFontMetrics>

// Colours come from the theme's style sheet, which matches on these
// properties; a changed property only shows after the widget is re-polished.
static void setStyleProperty(QWidget *w, const char *name, const QVariant &value)
{
    w->setProperty(name, value);
    w->style()->unpolish(w);
    w->style()->polish(w);
    w->update();
}

#if defined(LINUX)
  #include "powermate.h"
#endif

//#include "Band.h"
//#include "UI.h"

vfo::vfo(QWidget *parent) : QFrame(parent), ui(new Ui::vfo)
{
    ui->setupUi(this);
    vfohotstep = 100;
    curstep = 2;
    setStepMark();
    selectedVFO = 'A';
    ptt = false;
    setVfoBtnColour();

//  setBandButton group ID numbers;
    ui->btnGrpBand->setId(ui->bandBtn_00, 0); // 160
    ui->btnGrpBand->setId(ui->bandBtn_01, 1); // 80
    ui->btnGrpBand->setId(ui->bandBtn_02, 2);
    ui->btnGrpBand->setId(ui->bandBtn_03, 3);
    ui->btnGrpBand->setId(ui->bandBtn_04, 4);
    ui->btnGrpBand->setId(ui->bandBtn_05, 5);
    ui->btnGrpBand->setId(ui->bandBtn_06, 6); // etc.
    ui->btnGrpBand->setId(ui->bandBtn_07, 7);
    ui->btnGrpBand->setId(ui->bandBtn_08, 8);
    ui->btnGrpBand->setId(ui->bandBtn_09, 9);
    ui->btnGrpBand->setId(ui->bandBtn_10, 10); // 6
    ui->btnGrpBand->setId(ui->bandBtn_11, 11); // GEN
    ui->btnGrpBand->setId(ui->bandBtn_12, 12); // WWV

    // mouse input on the digits, band buttons and RIT slider (see eventFilter)
    for (QLabel *l : { ui->lbl_Amhz, ui->lbl_Akhz, ui->lbl_Ahz, ui->lbl_Bmhz, ui->lbl_Bkhz, ui->lbl_Bhz })
        l->installEventFilter(this);
    for (QAbstractButton *b : ui->btnGrpBand->buttons())
        b->installEventFilter(this);
    ui->hSlider->installEventFilter(this);
    ui->frame_2->installEventFilter(this);      // events of disabled digit labels

    connect(ui->btnGrpBand, &QButtonGroup::idClicked, this, &vfo::btnGrpClicked);
    connect(ui->hSlider, &QSlider::valueChanged, this, &vfo::processRIT);
    connect(ui->receiverSelectCB, &QComboBox::currentIndexChanged, this, &vfo::changeReceiver);

// Powermate related stuff
#if defined(LINUX)
    PmInput *input = new PmInput();
    connect(input, SIGNAL(pressed()), this, SLOT(press()));
    connect(input, SIGNAL(released()), this, SLOT(release()));
    connect(input, SIGNAL(rotated(int)), this, SLOT(increase(int)));
    input->start();
#endif

}

vfo::~vfo()
{
    delete ui;
}


void vfo::resetSelectedReceiver(void)
{
    ui->receiverSelectCB->clear();
}

void vfo::changeReceiver(int index)
{
    emit receiverChanged((int8_t)index);
}

void vfo::setCurrentReceiver(int index)
{
    ui->receiverSelectCB->setCurrentIndex(index);
}

void vfo::setSelectedReceiver(QString item)
{
    ui->receiverSelectCB->addItem(item);
}

void vfo::setFrequency(int freq)
{
    if (selectedVFO == 'A' || selectedVFO == 'S') {
        writeA(freq);
    } else // if (!ui->pBtnSubRx->isChecked()) {
        writeB(freq);
   // } else writeA(freq);
}

void vfo::processRIT(int rit)  //rit holds slider value
{
    static int prevRITfreq = 0;

    if (ui->pBtnRIT->isChecked()) {
        emit frequencyMoved(prevRITfreq - rit, 1);
    }
    prevRITfreq = rit;
    ui->label_5->setText(QString("%1").arg(rit));
}

void vfo::on_pBtnRIT_clicked()
{
    int chkd = 1;

    if (ui->pBtnRIT->isChecked()) {
        chkd = -1;
    }
    if (ui->hSlider->value() != 0) {
        emit frequencyMoved(ui->hSlider->value() * chkd, 1);
    }
}

void vfo::btnGrpClicked(int btn)
{
    emit bandBtnClicked(btn);
}

void vfo::receiverChangedSlot(int index)
{
    emit receiverChanged(index);
}

void vfo::timerEvent(QTimerEvent *event)
 {
    if (event->timerId() == timer.timerId()) {
        timer.stop();
        if (ui->btnGrpBand->checkedButton() != nullptr)
            setStyleProperty(ui->btnGrpBand->checkedButton(), "flash", false);
    } else {
        QWidget::timerEvent(event);
    }
}

// Mouse input on the VFO goes through event filters on the widgets themselves
// (digit labels, band buttons, RIT slider), so it keeps working wherever a
// layout places them; it used to depend on fixed pixel positions in vfo.ui.
bool vfo::eventFilter(QObject *obj, QEvent *event)
{
    QLabel *label = qobject_cast<QLabel *>(obj);

    // The other VFO's digits are disabled, and Qt passes a disabled widget's
    // mouse events to its parent: find the digit label under the pointer here.
    if (obj == ui->frame_2 && (event->type() == QEvent::Wheel || event->type() == QEvent::MouseButtonPress))
    {
        QPoint p = event->type() == QEvent::Wheel ? static_cast<QWheelEvent *>(event)->position().toPoint()
                                                  : static_cast<QMouseEvent *>(event)->pos();
        QLabel *under = qobject_cast<QLabel *>(ui->frame_2->childAt(p));
        if (under == nullptr || digitBase(under) < 0)
            return QFrame::eventFilter(obj, event);
        int x = under->mapFrom(ui->frame_2, p).x();
        if (event->type() == QEvent::Wheel)
        {
            digitWheel(digitAt(under, x), static_cast<QWheelEvent *>(event)->angleDelta().y());
            return true;
        }
        if (static_cast<QMouseEvent *>(event)->button() == Qt::RightButton)
        {
            digitRightClick(digitAt(under, x));
            return true;
        }
        return QFrame::eventFilter(obj, event);
    }

    if (label != nullptr && digitBase(label) >= 0)
    {
        if (event->type() == QEvent::Wheel)
        {
            QWheelEvent *w = static_cast<QWheelEvent *>(event);
            digitWheel(digitAt(label, (int)w->position().x()), w->angleDelta().y());
            return true;
        }
        if (event->type() == QEvent::MouseButtonPress
            && static_cast<QMouseEvent *>(event)->button() == Qt::RightButton)
        {
            digitRightClick(digitAt(label, static_cast<QMouseEvent *>(event)->pos().x()));
            return true;
        }
        return QFrame::eventFilter(obj, event);
    }
    if (event->type() == QEvent::MouseButtonPress
        && static_cast<QMouseEvent *>(event)->button() == Qt::RightButton)
    {
        QAbstractButton *b = qobject_cast<QAbstractButton *>(obj);
        if (b != nullptr && ui->btnGrpBand->buttons().contains(b))
        {
            // right-click on a band button: store the band memory (button flashes)
            timer.start(500, this);
            if (ui->btnGrpBand->checkedButton() != nullptr)
                setStyleProperty(ui->btnGrpBand->checkedButton(), "flash", true);
            emit rightBandClick();  //connected to Band:quickMemStore via UI:quickMemStore
            return true;
        }
        if (obj == ui->hSlider)
        {
            ui->hSlider->setValue(0);   // right-click resets RIT
            return true;
        }
    }
    return QFrame::eventFilter(obj, event);
}


// The position of a digit label's first digit in the 9-digit frequency
// (0 MHz, 3 kHz, 6 Hz), plus 10 for VFO B; -1 for any other label.
int vfo::digitBase(QLabel *label)
{
    if (label == ui->lbl_Amhz) return 0;
    if (label == ui->lbl_Akhz) return 3;
    if (label == ui->lbl_Ahz) return 6;
    if (label == ui->lbl_Bmhz) return 10;
    if (label == ui->lbl_Bkhz) return 13;
    if (label == ui->lbl_Bhz) return 16;
    return -1;
}


// Which digit is at x in a digit label: the labels are right-aligned and the
// digits all have the same width. Returns 0 ... 8 for VFO A, 10 ... 18 for B.
int vfo::digitAt(QLabel *label, int x)
{
    QFontMetrics fm(label->font());
    int charW = qMax(1, fm.horizontalAdvance(QLatin1Char('0')));
    int fromRight = label->contentsRect().right() - x;
    int slot = 2 - (fromRight < 0 ? 0 : fromRight / charW);

    return digitBase(label) + qBound(0, slot, 2);
}


// Right-click on a digit: round the frequency to that digit.
void vfo::digitRightClick(int digit)
{
    bool isVFOa = false;
    int cnt;
    long long freq, newFreq;

    if (digit < 9) {    // 0 ... 8 is vfoA
        freq = readA();
        isVFOa = true;
    }
    else {                  // 10 ... 18 is vfoB
        digit = digit - 10; // so convert to 0 ... 8.
        freq = readB();
    }
    for (cnt = digit; cnt < 9; cnt++) {
        ui->hSlider->setValue(0);
    }
    double freqd = (double)freq;
    newFreq = (long long)(floor(freqd/pow(10,9-digit)+.5)*pow(10,9-digit));
    freq = freq-newFreq;
    if (isVFOa) {   //We right clicked on vfoA
        if(selectedVFO == 'A' || selectedVFO == 'S') {
            emit frequencyMoved(freq, 1);
        }
        else {
            writeA(newFreq);
        }
    }
    else if(selectedVFO == 'B') {
        emit frequencyMoved(freq, 1);
    }
    else {
        writeB(newFreq);
    }
}


// Mouse wheel on a digit: step the frequency by one in that digit.
void vfo::digitWheel(int digit, int angleDeltaY)
{
    long long x;
    int direction = -1;
    bool isVfoA = true;
    static const int mult[9] = {100000000,10000000,1000000,100000,10000,1000,100,10,1};

    if (angleDeltaY < 0) direction = 1;  // x becomes pos or neg depending on wheel rotation.
    if (digit > 9) { // 10 ... 18 is vfoB
        digit = digit - 10; // so convert to 0 ... 8.
        isVfoA = false;
    }
    x = mult[digit]*direction;
    if(isVfoA) {    //If true we scrolled on vfoA
        if(selectedVFO == 'A' || selectedVFO == 'S') {
            emit frequencyMoved(x, 1);
        }
        else {
            writeA(readA() - x);
        }
    }
    else {  //We scrolled on vfoB
        if(selectedVFO == 'B') {
            emit frequencyMoved(x, 1);
        }
        else {
            writeB(readB() - x);
        }
    }
}


// Tuning knob (Front Panel layout): detents > 0 tune up by the hot-key step.
void vfo::knobTurned(int detents)
{
    emit frequencyMoved(-detents * vfohotstep, 1);
}


// Step of the knob and the arrow hot keys: 1 Hz ... 1 MHz, cycling.
void vfo::nextStep(void)
{
    vfohotkey("StepUp");
}


QString vfo::stepText(void) const
{
    if (vfohotstep >= 1000000) return QString("%1 MHz").arg(vfohotstep / 1000000);
    if (vfohotstep >= 1000) return QString("%1 kHz").arg(vfohotstep / 1000);
    return QString("%1 Hz").arg(vfohotstep);
}


void vfo::writeA(long long freq)
{


    QString myStr;
    QString uOn;
    QString uOff;
    int cnt = 0;
    int stgChrs;

    myStr.setNum(freq);
    stgChrs = myStr.size() -1;
    ui->lbl_Ahz->setText("");  // Clear the screen for VFO A
    ui->lbl_Akhz->setText("");
    ui->lbl_Amhz->setText("");
    for (cnt = stgChrs; cnt > -1; cnt--) {
        if (stgChrs - cnt < 3) ui->lbl_Ahz->setText(uOn+myStr.at(cnt)+uOff+ui->lbl_Ahz->text());
        else if (stgChrs - cnt < 6) ui->lbl_Akhz->setText(uOn+myStr.at(cnt)+uOff+ui->lbl_Akhz->text());
        else ui->lbl_Amhz->setText(uOn+myStr.at(cnt)+uOff+ui->lbl_Amhz->text());
    }
}

void vfo::writeB(long long freq)
{
    QString myStr;
    int cnt = 0;
    int stgChrs;

    myStr.setNum(freq);
    stgChrs = myStr.size() -1;
    ui->lbl_Bhz->setText("");  // Clear the screen for VFO B
    ui->lbl_Bkhz->setText("");
    ui->lbl_Bmhz->setText("");
    for (cnt = stgChrs; cnt > -1; cnt--)
    {
        if (stgChrs - cnt < 3) ui->lbl_Bhz->setText(myStr.at(cnt)+ui->lbl_Bhz->text());
        else if (stgChrs - cnt < 6) ui->lbl_Bkhz->setText(myStr.at(cnt)+ui->lbl_Bkhz->text());
        else ui->lbl_Bmhz->setText(myStr.at(cnt)+ui->lbl_Bmhz->text());
    }
}

void vfo::checkBandBtn(int band)
{
//qDebug()<<Q_FUNC_INFO<<": Value of band button is ... "<<band;
    ui->btnGrpBand->button(band)->setChecked(true);
    ui->btnGrpBand->button(band)->setFocus();
}

long long vfo::readA()
{
    QString myStr;

    myStr = (ui->lbl_Amhz->text() + ui->lbl_Akhz->text() + ui->lbl_Ahz->text());
    return myStr.toLongLong();
}

long long vfo::readB()
{
    QString myStr;

    myStr = ui->lbl_Bmhz->text() + ui->lbl_Bkhz->text() + ui->lbl_Bhz->text();
    return myStr.toLongLong();
}

void vfo::on_pBtnvfoA_clicked()
{
    if (selectedVFO != 'A' && ptt == false) {
        if (ui->pBtnRIT->isChecked()) {
            ui->pBtnRIT->setChecked(false);
            on_pBtnRIT_clicked();
        }
        selectedVFO = 'A';
        setVfoBtnColour();
        vfoEnabled(true, false);
        emit frequencyChanged(readA());
    }
}

void vfo::on_pBtnvfoB_clicked()
{
    if (selectedVFO != 'B' && ptt == false) {
        if (ui->pBtnRIT->isChecked()) {
            ui->pBtnRIT->setChecked(false);
            on_pBtnRIT_clicked();
        }
        selectedVFO = 'B';
        setVfoBtnColour();
        vfoEnabled(false, true);
        emit frequencyChanged(readB());
    }
}

void vfo::vfoEnabled(bool setA, bool setB)
// Set the screen info for the vfo in use to enabled.
{
    ui->lbl_Ahz->setEnabled(setA); //These are the labels used
    ui->lbl_Akhz->setEnabled(setA);//to draw the frequency display.
    ui->lbl_Amhz->setEnabled(setA);
    ui->label->setEnabled(setA);   //The MHz decimal
    ui->label_2->setEnabled(setA); //The Khz comma
    ui->lbl_Bhz->setEnabled(setB);
    ui->lbl_Bkhz->setEnabled(setB);
    ui->lbl_Bmhz->setEnabled(setB);
    ui->label_3->setEnabled(setB);
    ui->label_4->setEnabled(setB);
}

void vfo::on_pBtnScanDn_clicked()
{
    ui->pBtnScanUp->setChecked(false);
}

void vfo::on_pBtnScanUp_clicked()
{
    ui->pBtnScanUp->setChecked(false);
}

void vfo::on_toolBtnUp_clicked()
{
    emit vfoStepBtnClicked(-1);  //Direction: 1 = down, -1 = up
}

void vfo::on_toolBtnDn_clicked()
{
    emit vfoStepBtnClicked(1);
}

void vfo::on_pBtnExch_clicked()
{
    long long exchTemp1;
    long long exchTemp2;

    exchTemp1 = readA();
    exchTemp2 = readB();

    writeA(exchTemp2);
    writeB(exchTemp1);
    if(selectedVFO == 'B') {
        emit frequencyChanged(exchTemp1);
    } else {
        emit frequencyChanged(exchTemp2);
    }
}

void vfo::on_pBtnAtoB_clicked()
{
    writeB(readA());
    emit frequencyChanged(readA()); //Doesn't matter which vfo as both now the same freq
}

void vfo::on_pBtnBtoA_clicked()
{
    writeA(readB());
    emit frequencyChanged(readB());
}

void vfo::readSettings(QSettings* settings)
{
    settings->beginGroup("vfo");
    writeA(settings->value("vfoB_f",14234567).toInt()); // vfoA initial settings from band.ccp
    writeB(settings->value("vfoB_f",14234567).toInt()); // vfoA initial settings from band.ccp
    settings->endGroup();
}

void vfo::writeSettings(QSettings* settings)
{
    settings->beginGroup("vfo");
    settings->setValue("vfoB_f", readB());
    settings->endGroup();
}


void vfo::keyPressEvent( QKeyEvent * event){
    //qDebug() << event->key();
    if(event->key() == Qt::Key_Up) {
       vfohotkey("StepUp");
       event->accept();
    }
    else if(event->key() == Qt::Key_Down) {
       vfohotkey("StepDown");
       event->accept();
    }
    else if(event->key() == Qt::Key_Left) {
       vfohotkey("FreqUp");
       event->accept();
    }
    else if(event->key() == Qt::Key_Right) {
       vfohotkey("FreqDown");
       event->accept();
    }
    else {
       event->ignore();
    }

}
// Powermate stuff begin

void vfo::decrease(int n) {
	emit frequencyMoved(vfohotstep, n);
	qDebug()<<Q_FUNC_INFO<<": Powermate rotated";
}

void vfo::increase(int n) {
        decrease(-n);
}
// Powermate press emulates arrow up key 
void vfo::press() {
	vfohotkey("StepUp");
        qDebug()<<Q_FUNC_INFO<<": Powermate pressed";

}

void vfo::release() {

	qDebug()<<Q_FUNC_INFO<<": Powermate released";
}
// Powermate stuff end

void vfo::vfohotkey(QString cmd){
    if (cmd.compare("FreqDown") == 0){
        emit frequencyMoved(vfohotstep, -1);
        //qDebug() <<"cmd=" <<cmd;
        return;
}
    if (cmd.compare("FreqUp") == 0){
        emit frequencyMoved(vfohotstep, 1);
        //qDebug() <<"cmd=" <<cmd <<"vfohotstep" <<vfohotstep;
        return;
}
    static const int mult[7] = {1,10,100,1000,10000,100000,1000000};
    if (cmd.compare("StepUp") == 0  && curstep <6){
        //qDebug() <<"Step Up old =" <<vfohotstep << " curstep" << curstep;
        curstep++;
        vfohotstep = mult[curstep];
        //qDebug() <<"new =" <<vfohotstep;
        setStepMark();
        return;
}
    if (cmd.compare("StepUp") == 0  && curstep == 6){
        //qDebug() <<"Step Up Wrap old =" <<vfohotstep << " curstep" << curstep;
        curstep = 0;
        vfohotstep = mult[curstep];
        //qDebug() <<"new =" <<vfohotstep;
        setStepMark();
        return;
}


    if (cmd.compare("StepDown") == 0  && curstep >0){
        //qDebug() <<"old =" <<vfohotstep;
        curstep--;
        vfohotstep = mult[curstep];
        //qDebug() <<"new =" <<vfohotstep;
        setStepMark();
        return;
    }
    return;

}

void vfo::setStepMark()
{
    ui->m0->hide();
    ui->m1->hide();
    ui->m2->hide();
    ui->m3->hide();
    ui->m4->hide();
    ui->m5->hide();
    ui->m6->hide();
    //qDebug() <<"setStepMark new =" <<curstep;
    switch (curstep){
      case 0:
        ui->m0->show();
        break;
      case 1:
        ui->m1->show();
        break;
      case 2:
        ui->m2->show();
        break;
      case 3:
        ui->m3->show();
        break;
      case 4:
        ui->m4->show();
        break;
      case 5:
        ui->m5->show();
        break;
      case 6:
        ui->m6->show();
        break;
    }
    emit stepChanged(stepText());
}

void vfo::refocus()
{
   ui->frame_2->setFocus();
}

void vfo::setVfoBtnColour()
{
    // "rx": the VFO in use, "tx": transmitting on it, "split": the transmit
    // VFO of a split pair; the theme decides the colours
    QString a = "", b = "";

    switch (selectedVFO)
    {
    case 'A':
        a = ptt ? "tx" : "rx";
        break;
    case 'B':
        b = ptt ? "tx" : "rx";
        break;
    case 'S':
        if (ptt)
            b = "tx";
        else
        {
            a = "rx";
            b = "split";
        }
        break;
    }
    setStyleProperty(ui->pBtnvfoA, "vfoState", a);
    setStyleProperty(ui->pBtnvfoB, "vfoState", b);
}

void vfo::pttChange(bool pttState)
{
    long long temp;

    ptt = pttState;
    if(ptt) { // Going from Rx to Tx
        if(selectedVFO=='S') { //We are going to transmit on vfoB frequency
            temp = readA();                 //Because we are switched to vfoA we will place the
            emit frequencyChanged(readB()); //value of vfoB in it when doing the frequency change
            writeA(temp);                   //hence needing to save and restore vfoA via temp.
        }
    } else { // Going from Tx to Rx
        if(selectedVFO=='S') { //We are going to receive on vfoA frequency
            emit frequencyChanged(readA());
        }
    }
    setVfoBtnColour();
}


VfoParts vfo::parts(void)
{
    VfoParts p;

    p.display = ui->frame_2;
    p.rowA = { ui->lbl_Amhz, ui->label, ui->lbl_Akhz, ui->label_2, ui->lbl_Ahz };
    p.rowB = { ui->lbl_Bmhz, ui->label_3, ui->lbl_Bkhz, ui->label_4, ui->lbl_Bhz };
    p.stepMarks = { ui->m0, ui->m1, ui->m2, ui->m3, ui->m4, ui->m5, ui->m6 };
    p.vfoA = ui->pBtnvfoA; p.vfoB = ui->pBtnvfoB;
    p.aToB = ui->pBtnAtoB; p.bToA = ui->pBtnBtoA; p.exch = ui->pBtnExch; p.rit = ui->pBtnRIT;
    p.scanDn = ui->pBtnScanDn; p.scanUp = ui->pBtnScanUp;
    p.up = ui->toolBtnUp; p.down = ui->toolBtnDn;
    for (int id = 0; id <= 12; id++)
        if (ui->btnGrpBand->button(id) != nullptr)
            p.bands.append(ui->btnGrpBand->button(id));
    p.selectedLabel = ui->label_6; p.ritValue = ui->label_5;
    p.receiver = ui->receiverSelectCB; p.ritSlider = ui->hSlider;
    p.lines = { ui->line, ui->line_2 };
    return p;
}
