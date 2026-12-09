/*
 * UIFrontPanel.cpp - the Front Panel layout of QtRadio's main window
 *
 * Built from the same widgets as the classic layout (they keep all their
 * behaviour), arranged like a transceiver's front panel:
 *
 *   [ S-meter | LCD: status, VFO A, VFO B | VFO keys | tuning knob ]
 *   [ band buttons                    | mode buttons                ]
 *   [ panadapter / waterfall          | receiver, RIT, gains,       ]
 *   [                                 | Main/Mute, DSP, AGC, EQ/TNF ]
 *   [ hardware                        | TX spectrum, MIC, MOX       ]
 *
 * Applied at start-up when the Front Panel theme is selected; colours and
 * fonts come from themes/frontpanel.qss.
 */
#include "UI.h"
#include "TuneKnob.h"
#include "Theme.h"

#include <QBoxLayout>
#include <QGridLayout>
#include <QToolButton>
#include <QLabel>
#include <QComboBox>
#include <QSlider>
#include <QProgressBar>
#include <QFontMetrics>
#include <QSplitter>
#include <QTabWidget>
#include <QGroupBox>
#include <QSpacerItem>
#include <QStyle>
#include <QAbstractButton>
#include <algorithm>
#include <QGraphicsView>
#include <QEvent>
#include <QSettings>
#include "Audioinput.h"



// A one-click button for a checkable menu action, kept in step with it both ways.
static QToolButton *actionButton(QAction *action, const QString &label, QWidget *parent)
{
    QToolButton *b = new QToolButton(parent);

    b->setText(label);
    b->setCheckable(true);
    b->setChecked(action->isChecked());
    b->setToolTip(QString(action->text()).remove('&'));
    b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    b->setMinimumHeight(26);
    QObject::connect(b, &QToolButton::clicked, action, [action, b]()
    {
        action->trigger();
        b->setChecked(action->isChecked());      // an exclusive group may refuse
    });
    QObject::connect(action, &QAction::toggled, b, &QToolButton::setChecked);
    QObject::connect(action, &QAction::changed, b, [action, b]()
    {
        b->setEnabled(action->isEnabled());
        b->setVisible(action->isVisible());
    });
    return b;
}


// A filter select button: its text is the filter's name (the menu action's
// text, set by UI for the current mode), and it follows that name when it changes
static QToolButton *filterButton(QAction *action, QWidget *parent)
{
    QToolButton *b = actionButton(action, QString(), parent);
    auto refresh = [action, b]()
    {
        QString name = QString(action->text()).remove('&');
        b->setText(name);
        b->setToolTip(name);
    };
    refresh();
    QObject::connect(action, &QAction::changed, b, refresh);
    return b;
}


// Scales a graphics view's scene to fill the view (the TX spectrum's scene
// has a fixed size).
class FitSceneFilter : public QObject
{
public:
    explicit FitSceneFilter(QGraphicsView *view) : QObject(view), view(view) {}

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (watched == view && event->type() == QEvent::Resize)
        {
            QRectF scene = view->sceneRect();
            QSize area = view->viewport()->size();
            if (scene.width() > 0 && scene.height() > 0)
                view->setTransform(QTransform::fromScale(area.width() / scene.width(), area.height() / scene.height()));
        }
        return QObject::eventFilter(watched, event);
    }

private:
    QGraphicsView *view;
};


static QString micText(int db)
{
    return QString("%1%2 dB").arg(db > 0 ? "+" : "").arg(db);
}


static QLabel *caption(const QString &text, QWidget *parent)
{
    QLabel *l = new QLabel(text, parent);

    l->setObjectName("fpCaption");
    return l;
}


static QFrame *panelFrame(const char *name, QWidget *parent)
{
    QFrame *f = new QFrame(parent);

    f->setObjectName(name);
    return f;
}


void UI::applyFrontPanelLayout(void)
{
    QWidget *central = widget.centralwidget;
    QVBoxLayout *rows = widget.verticalLayout;
    VfoParts v = widget.vfoFrame->parts();
    CtlParts c = widget.ctlFrame->parts();

    // ---- panel row: meter, LCD, VFO keys, knob ----------------------------
    QFrame *panel = panelFrame("fpPanel", central);
    QHBoxLayout *panelRow = new QHBoxLayout(panel);
    panelRow->setContentsMargins(12, 10, 12, 10);
    panelRow->setSpacing(14);

    // the meter draws its own card (Meter face), so its classic box goes
    widget.sMFrame->setFrameShape(QFrame::NoFrame);
    widget.sMFrame->setFixedSize(228, 150);
    panelRow->addWidget(widget.sMFrame, 0, Qt::AlignVCenter);

    // The vfo widget itself becomes the LCD, so it keeps keyboard focus for
    // the tuning hot keys; its classic-only parts are hidden.
    vfo *lcd = widget.vfoFrame;
    lcd->setProperty("fp", true);
    lcd->setMinimumSize(0, 0);
    lcd->setMaximumSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX);
    lcd->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    QWidget *parked = new QWidget(lcd);                 // never shown
    parked->hide();
    for (QWidget *w : v.stepMarks)
        w->setParent(parked);
    for (QWidget *w : v.lines)
        w->setParent(parked);

    QVBoxLayout *lcdCol = new QVBoxLayout(lcd);
    lcdCol->setContentsMargins(16, 8, 16, 8);
    lcdCol->setSpacing(2);
    fpStatus = new QLabel(lcd);
    fpStatus->setObjectName("fpStatus");
    lcdCol->addWidget(fpStatus);

    QFrame *display = v.display;
    QVBoxLayout *digits = new QVBoxLayout(display);
    digits->setContentsMargins(0, 0, 0, 0);
    digits->setSpacing(0);
    for (const QList<QLabel *> &row : { v.rowA, v.rowB })
    {
        QHBoxLayout *line = new QHBoxLayout();
        line->setSpacing(0);
        line->addStretch(1);
        for (QLabel *l : row)
            line->addWidget(l, 0, Qt::AlignBottom);
        line->addStretch(1);
        digits->addLayout(line);
    }
    display->setMinimumSize(0, 0);
    display->setMaximumSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX);
    lcdCol->addWidget(display, 1);
    panelRow->addWidget(lcd, 1);

    QWidget *keys = new QWidget(panel);
    QGridLayout *keyGrid = new QGridLayout(keys);
    keyGrid->setContentsMargins(0, 0, 0, 0);
    keyGrid->setSpacing(6);
    keyGrid->addWidget(v.vfoA, 0, 0);
    keyGrid->addWidget(v.aToB, 0, 1);
    keyGrid->addWidget(v.bToA, 0, 2);
    keyGrid->addWidget(v.vfoB, 1, 0);
    keyGrid->addWidget(v.exch, 1, 1);
    keyGrid->addWidget(v.rit, 1, 2);
    QHBoxLayout *arrows = new QHBoxLayout();
    arrows->setSpacing(4);
    v.down->setArrowType(Qt::DownArrow);
    v.up->setArrowType(Qt::UpArrow);
    arrows->addWidget(v.down);
    arrows->addWidget(v.up);
    keyGrid->addLayout(arrows, 2, 0);
    v.scanDn->setText("◀ Scan");
    v.scanUp->setText("Scan ▶");
    keyGrid->addWidget(v.scanDn, 2, 1);
    keyGrid->addWidget(v.scanUp, 2, 2);
    for (QWidget *w : { (QWidget *)v.vfoA, (QWidget *)v.vfoB, (QWidget *)v.aToB, (QWidget *)v.bToA,
                        (QWidget *)v.exch, (QWidget *)v.rit, (QWidget *)v.scanDn, (QWidget *)v.scanUp,
                        (QWidget *)v.up, (QWidget *)v.down })
    {
        w->setMinimumSize(0, 28);
        w->setMaximumSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX);
        w->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    }
    keys->setMinimumWidth(230);
    panelRow->addWidget(keys, 0, Qt::AlignVCenter);

    QVBoxLayout *knobCol = new QVBoxLayout();
    knobCol->setSpacing(4);
    TuneKnob *knob = new TuneKnob(panel);
    knob->setObjectName("fpKnob");
    QPushButton *step = new QPushButton("STEP " + lcd->stepText(), panel);
    step->setObjectName("fpStep");
    step->setToolTip("Tuning step of the knob and the arrow keys: click for the next step");
    connect(knob, &TuneKnob::turned, lcd, &vfo::knobTurned);
    connect(step, &QPushButton::clicked, lcd, &vfo::nextStep);
    connect(lcd, &vfo::stepChanged, step, [step](QString s) { step->setText("STEP " + s); });
    knobCol->addWidget(knob, 0, Qt::AlignHCenter);
    knobCol->addWidget(step, 0, Qt::AlignHCenter);
    panelRow->addLayout(knobCol);

    // ---- band and mode strips ---------------------------------------------
    QHBoxLayout *strips = new QHBoxLayout();
    strips->setSpacing(10);
    QFrame *bands = panelFrame("fpStrip", central);
    QHBoxLayout *bandRow = new QHBoxLayout(bands);
    bandRow->setContentsMargins(10, 6, 10, 6);
    bandRow->setSpacing(4);
    bandRow->addWidget(caption("BAND", bands));
    for (QAbstractButton *b : v.bands)
    {
        b->setMinimumSize(0, 26);
        b->setMaximumSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX);
        b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        bandRow->addWidget(b);
    }
    strips->addWidget(bands, 13);

    QFrame *modes = panelFrame("fpStrip", central);
    fpModeRow = new QHBoxLayout(modes);
    fpModeRow->setContentsMargins(10, 6, 10, 6);
    fpModeRow->setSpacing(4);
    fpModeRow->addWidget(caption("MODE", modes));
    struct { QAction *a; const char *label; } modeList[] = {
        { widget.actionLSB, "LSB" }, { widget.actionUSB, "USB" }, { widget.actionDSB, "DSB" },
        { widget.actionCWL, "CWL" }, { widget.actionCWU, "CWU" }, { widget.actionAM, "AM" },
        { widget.actionSAM, "SAM" }, { widget.actionFMN, "FMN" }, { widget.actionDIGL, "DIGL" },
        { widget.actionDIGU, "DIGU" } };
    for (auto &m : modeList)
        fpModeRow->addWidget(actionButton(m.a, m.label, modes));
    fpModeStrip = modes;
    strips->addWidget(modes, 11);
    updateFrontPanelPluginModes();

    // ---- main row: spectrum over the hardware row, the side column beside both
    QHBoxLayout *mainRow = new QHBoxLayout();
    mainRow->setSpacing(10);
    // spectrum and the hardware row share a splitter: drag the divider to
    // trade waterfall height against the hardware panels
    QSplitter *split = new QSplitter(Qt::Vertical, central);
    split->setObjectName("fpSplit");
    split->setChildrenCollapsible(false);
    QWidget *spectrumHost = new QWidget(split);
    rows->removeItem(widget.horizontalLayout_4);
    widget.horizontalLayout_4->setParent(nullptr);
    spectrumHost->setLayout(widget.horizontalLayout_4);
    widget.horizontalLayout_4->setContentsMargins(0, 0, 0, 0);
    rows->removeWidget(widget.widget_3);
    split->addWidget(spectrumHost);
    split->addWidget(widget.widget_3);
    split->setStretchFactor(0, 3);
    split->setStretchFactor(1, 1);
    split->setSizes({ 420, 200 });
    mainRow->addWidget(split, 1);

    QFrame *aside = panelFrame("fpAside", central);
    aside->setFixedWidth(250);
    QVBoxLayout *side = new QVBoxLayout(aside);
    side->setContentsMargins(12, 8, 12, 8);
    side->setSpacing(4);

    side->addWidget(caption("RECEIVER", aside));
    v.receiver->setMinimumSize(0, 26);
    v.receiver->setMaximumSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX);
    v.selectedLabel->hide();
    side->addWidget(v.receiver);

    QHBoxLayout *ritRow = new QHBoxLayout();
    ritRow->addWidget(caption("RIT", aside));
    v.ritSlider->setMinimumSize(0, 20);
    v.ritSlider->setMaximumSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX);
    ritRow->addWidget(v.ritSlider, 1);
    v.ritValue->setMinimumSize(40, 0);
    v.ritValue->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    ritRow->addWidget(v.ritValue);
    side->addLayout(ritRow);

    for (QWidget *w : { (QWidget *)c.speakerLabel, (QWidget *)c.speaker, (QWidget *)c.audioLabel, (QWidget *)c.audio })
    {
        w->setMinimumSize(0, 0);
        w->setMaximumSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX);
        side->addWidget(w);
    }
    // Main and Mute go with the audio gains
    QHBoxLayout *audioKeys = new QHBoxLayout();
    for (QWidget *w : { (QWidget *)c.master, (QWidget *)c.mute })
    {
        w->setMinimumSize(0, 26);
        w->setMaximumSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX);
        audioKeys->addWidget(w);
    }
    side->addLayout(audioKeys);

    side->addWidget(caption("DSP", aside));
    QGridLayout *dsp = new QGridLayout();
    dsp->setSpacing(4);
    // one row, to leave the column's height for the TX spectrum
    dsp->addWidget(actionButton(widget.actionNR, "NR", aside), 0, 0);
    dsp->addWidget(actionButton(widget.actionNB, "NB", aside), 0, 1);
    dsp->addWidget(actionButton(widget.actionSDROM, "NB2", aside), 0, 2);
    dsp->addWidget(actionButton(widget.actionANF, "ANF", aside), 0, 3);
    dsp->addWidget(actionButton(widget.actionSquelchEnable, "SQL", aside), 0, 4);
    side->addLayout(dsp);

    side->addWidget(caption("AGC", aside));
    QHBoxLayout *agc = new QHBoxLayout();
    agc->setSpacing(4);
    agc->addWidget(actionButton(widget.actionLong, "LONG", aside));
    agc->addWidget(actionButton(widget.actionSlow, "SLOW", aside));
    agc->addWidget(actionButton(widget.actionMedium, "MED", aside));
    agc->addWidget(actionButton(widget.actionFast, "FAST", aside));
    side->addLayout(agc);

    // equalizer switches and tracking notch filter buttons, moved from their
    // panel in the bottom row (which is then empty and hidden)
    side->addWidget(caption("EQ / TNF", aside));
    QHBoxLayout *eqTnf = new QHBoxLayout();
    eqTnf->setSpacing(4);
    widget.rxEqEnableCB->setText("RX EQ");
    widget.txEqEnableCB->setText("TX EQ");
    for (QWidget *w : { (QWidget *)widget.rxEqEnableCB, (QWidget *)widget.txEqEnableCB,
                        (QWidget *)widget.tnfButton, (QWidget *)widget.tnfAddButton })
    {
        w->setParent(aside);
        w->setMinimumSize(0, 0);
        w->setMaximumSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX);
        eqTnf->addWidget(w);
    }
    widget.tnfButton->setMinimumHeight(24);
    widget.tnfAddButton->setMinimumHeight(24);
    side->addLayout(eqTnf);
    widget.frame_2->hide();

    // TX spectrum just above MIC: it takes the column's spare height, and
    // its fixed 256 x 200 scene is scaled to whatever size it gets
    side->addWidget(caption("TX SPECTRUM", aside));
    QGraphicsView *tx = widget.txSpectrumView;
    tx->setParent(aside);
    tx->setMinimumSize(0, 70);
    tx->setMaximumSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX);
    tx->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    tx->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    tx->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    tx->installEventFilter(new FitSceneFilter(tx));
    side->addWidget(tx, 1);
    widget.widget_4->hide();            // its old place in the bottom row

    // ---- bottom row: the radio's own panel, then the bandscope, with a
    // divider between them (the panel was fixed at 500 pixels, with spacers
    // filling the rest of the row)
    QHBoxLayout *bottom = widget.horizontalLayout_6;
    for (int i = bottom->count() - 1; i >= 0; i--)
        if (bottom->itemAt(i)->spacerItem() != nullptr)
            delete bottom->takeAt(i);
    QSplitter *bottomSplit = new QSplitter(Qt::Horizontal, widget.widget_3);
    bottomSplit->setObjectName("fpBottomSplit");
    bottomSplit->setChildrenCollapsible(false);
    bottom->removeWidget(widget.hardwareTab);
    widget.hardwareTab->setMinimumSize(260, 75);
    widget.hardwareTab->setMaximumSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX);
    bottomSplit->addWidget(widget.hardwareTab);

    QFrame *scope = panelFrame("fpBandscope", bottomSplit);
    QVBoxLayout *scopeCol = new QVBoxLayout(scope);
    scopeCol->setContentsMargins(10, 6, 10, 8);
    scopeCol->setSpacing(4);
    scopeCol->addWidget(caption("BANDSCOPE", scope));
    fpBandscopeArea = new QWidget(scope);
    fpBandscopeArea->setObjectName("fpBandscopeArea");
    fpBandscopeArea->setMinimumSize(120, 60);
    QVBoxLayout *area = new QVBoxLayout(fpBandscopeArea);
    area->setContentsMargins(0, 0, 0, 0);
    fpBandscopeNote = new QLabel("Connect to a radio to see its bandscope", fpBandscopeArea);
    fpBandscopeNote->setObjectName("fpBandscopeNote");
    fpBandscopeNote->setAlignment(Qt::AlignCenter);
    fpBandscopeNote->setWordWrap(true);
    area->addWidget(fpBandscopeNote);
    scopeCol->addWidget(fpBandscopeArea, 1);
    // the filter select buttons (the Filter menu's 0 to 10), in a row above
    // the bandscope; the wrapper takes the bandscope's place in the split
    QWidget *scopeWrap = new QWidget(bottomSplit);
    scopeWrap->setObjectName("fpScopeWrap");
    QVBoxLayout *wrapCol = new QVBoxLayout(scopeWrap);
    wrapCol->setContentsMargins(0, 0, 0, 0);
    wrapCol->setSpacing(4);
    QHBoxLayout *filterRow = new QHBoxLayout();
    filterRow->setSpacing(3);
    QAction *filterActions[] = {
        widget.actionFilter_0, widget.actionFilter_1, widget.actionFilter_2, widget.actionFilter_3,
        widget.actionFilter_4, widget.actionFilter_5, widget.actionFilter_6, widget.actionFilter_7,
        widget.actionFilter_8, widget.actionFilter_9, widget.actionFilter_10
    };
    for (int i = 0; i < 11; i++)
        filterRow->addWidget(filterButton(filterActions[i], scopeWrap));
    wrapCol->addLayout(filterRow);
    wrapCol->addWidget(scope, 1);
    bottomSplit->addWidget(scopeWrap);
    bottomSplit->setStretchFactor(0, 0);
    bottomSplit->setStretchFactor(1, 1);
    bottomSplit->setSizes({ 640, 300 });
    bottom->addWidget(bottomSplit);

    // MIC gain just above the mic level bar and MOX
    QHBoxLayout *micRow = new QHBoxLayout();
    micRow->addWidget(caption("MIC", aside));
    fpMicSlider = new QSlider(Qt::Horizontal, aside);
    fpMicSlider->setObjectName("fpMicSlider");
    fpMicSlider->setRange(MIC_GAIN_MIN_DB, MIC_GAIN_MAX_DB);
    fpMicSlider->setPageStep(3);
    fpMicSlider->setToolTip(QString("Gain on this computer's microphone, %1 to +%2 dB").arg(MIC_GAIN_MIN_DB).arg(MIC_GAIN_MAX_DB));
    fpMicSlider->setValue(QSettings("FreeSDR", "QtRadioII").value("UI/mic_gain_local", 0).toInt());
    micRow->addWidget(fpMicSlider, 1);
    fpMicValue = new QLabel(aside);
    fpMicValue->setObjectName("fpMicValue");
    fpMicValue->setMinimumWidth(QFontMetrics(fpMicValue->font()).horizontalAdvance("+20 dB") + 4);
    fpMicValue->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    micRow->addWidget(fpMicValue);
    side->addLayout(micRow);
    fpMicValue->setText(micText(fpMicSlider->value()));
    // the saved gain is given to the mic input where UI creates it
    connect(fpMicSlider, &QSlider::valueChanged, this, &UI::fpMicGainChanged);

    c.level->setMinimumSize(0, 0);
    c.level->setMaximumSize(QWIDGETSIZE_MAX, 14);
    c.level->setToolTip("Mic level while transmitting");
    side->addWidget(c.level);
    c.mox->setMinimumSize(0, 38);
    c.mox->setMaximumSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX);
    side->addWidget(c.mox);
    mainRow->addWidget(aside);

    // ---- assemble: the old top row is empty now ---------------------------
    widget.widget_2->hide();
    rows->insertWidget(0, panel);
    rows->insertLayout(1, strips);
    rows->insertLayout(2, mainRow, 1);

    // re-polish: the Front Panel style sheet sizes the digits for this layout
    Theme::instance()->apply(Theme::instance()->currentId());
    for (QLabel *l : v.rowA + v.rowB)
        l->setMinimumWidth(QFontMetrics(l->font()).horizontalAdvance(l->objectName().startsWith("lbl_") ? "000" : ".") + 2);
    activeLayout = "frontpanel";
}


// Plugin modes (M17, ...) get mode buttons too; called whenever the plugin
// list changes.
void UI::updateFrontPanelPluginModes(void)
{
    if (fpModeRow == nullptr)
        return;
    for (QToolButton *b : fpPluginButtons)
        delete b;
    fpPluginButtons.clear();
    for (QAction *a : pluginModeActions)
    {
        QToolButton *b = actionButton(a, QString(a->text()).remove('&'), fpModeStrip);
        fpModeRow->addWidget(b);
        fpPluginButtons.append(b);
    }
}




// The MIC slider is QtRadio's own gain on the computer's microphone, the
// same whichever radio is connected (Audioinput.cpp).
void UI::fpMicGainChanged(int db)
{
    fpMicValue->setText(micText(db));
    audioinput->setMicGain(db);
    QSettings settings("FreeSDR", "QtRadioII");
    settings.setValue("UI/mic_gain_local", db);
}


// Collapse a page's fixed-height vertical gaps (they were sized for the tall
// tabbed panel; side by side the pages must fit the bottom row's height).
static void collapseFixedGaps(QLayout *layout)
{
    if (layout == nullptr)
        return;
    for (int i = 0; i < layout->count(); i++)
    {
        QLayoutItem *item = layout->itemAt(i);
        if (QSpacerItem *gap = item->spacerItem())
        {
            if (gap->sizePolicy().verticalPolicy() == QSizePolicy::Fixed && gap->sizeHint().height() > 0)
                gap->changeSize(gap->sizeHint().width(), 0, gap->sizePolicy().horizontalPolicy(), QSizePolicy::Fixed);
        }
        else if (item->layout() != nullptr)
            collapseFixedGaps(item->layout());
    }
    layout->invalidate();
}


// Front Panel: show a radio panel's tabs (Hermes RX, TX, IO; HackRF RX, TX)
// as boxes side by side, so they use the width the bottom row now has
// instead of hiding all but one. Panels without tabs are left as they are.
void UI::fpUnfoldRadioPanel(QWidget *panel)
{
    if (panel == nullptr)
        return;
    QTabWidget *tabs = panel->findChild<QTabWidget *>(QString(), Qt::FindDirectChildrenOnly);
    if (tabs == nullptr || tabs->parentWidget() == nullptr)
        return;
    QBoxLayout *holder = qobject_cast<QBoxLayout *>(tabs->parentWidget()->layout());
    if (holder == nullptr)
        return;

    QHBoxLayout *row = new QHBoxLayout();
    row->setSpacing(6);
    while (tabs->count() > 0)
    {
        QWidget *page = tabs->widget(0);
        QString title = tabs->tabText(0);
        tabs->removeTab(0);
        QGroupBox *box = new QGroupBox(title, panel);
        QVBoxLayout *boxCol = new QVBoxLayout(box);
        boxCol->setContentsMargins(4, 2, 4, 2);
        collapseFixedGaps(page->layout());
        // Boxes whose contents sit at fixed positions (no layout): check boxes
        // only, such as Hermes' IO pins (two columns), are stacked in one
        // column, column by column; anything else is told how wide it is.
        for (QGroupBox *g : page->findChildren<QGroupBox *>())
        {
            if (g->layout() != nullptr || g->children().isEmpty())
                continue;
            QList<QAbstractButton *> buttons = g->findChildren<QAbstractButton *>(QString(), Qt::FindDirectChildrenOnly);
            QList<QWidget *> widgets = g->findChildren<QWidget *>(QString(), Qt::FindDirectChildrenOnly);
            if (!buttons.isEmpty() && buttons.size() == widgets.size())
            {
                std::sort(buttons.begin(), buttons.end(), [](QAbstractButton *a, QAbstractButton *b)
                {
                    return a->x() != b->x() ? a->x() < b->x() : a->y() < b->y();
                });
                QVBoxLayout *column = new QVBoxLayout(g);
                column->setContentsMargins(9, 4, 9, 4);
                column->setSpacing(2);
                for (QAbstractButton *b : buttons)
                    column->addWidget(b);
                column->addStretch(1);
                g->setMinimumSize(0, 0);
                g->setMaximumSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX);
            }
            else
                g->setMinimumWidth(g->childrenRect().right() + 10);
        }
        page->setParent(box);
        boxCol->addWidget(page);
        page->show();
        row->addWidget(box, page->sizeHint().width());
    }
    holder->insertLayout(holder->indexOf(tabs), row);
    tabs->hide();

    // The panels have a fixed 539-pixel minimum height for the tabbed form;
    // side by side their contents decide.
    panel->setMinimumSize(0, 0);

    // the panel's own gaps, and its large title as a caption like the
    // rest of the Front Panel ("HERMES HARDWARE")
    collapseFixedGaps(panel->layout());
    for (QLabel *title : panel->findChildren<QLabel *>(QString(), Qt::FindDirectChildrenOnly))
        if (title->font().pointSizeF() > 14.0)
        {
            title->setObjectName("fpCaption");
            title->setFont(QFont());
            title->style()->unpolish(title);
            title->style()->polish(title);
        }
}


// Front Panel: start the built-in bandscope for the connected radio, or say
// why there is none.
void UI::fpShowBandscope(void)
{
    if (fpBandscopeArea == nullptr || current_index < 0)
        return;
    // started on connect only if the user last had it on (default: on)
    if (!QSettings("FreeSDR", "QtRadioII").value("UI/frontpanel_bandscope", true).toBool())
        return;
    if (!connection.rfstream[receiver_rfstream[current_index]].radio.bandscope_capable)
    {
        fpBandscopeNote->setText("This radio has no bandscope");
        fpBandscopeNote->show();
        return;
    }
    widget.actionBandscope->setChecked(true);
    enableBandscope(true);
}
