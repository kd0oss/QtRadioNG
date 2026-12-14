/* Copyright (C)
* 2026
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

/*
 * rade_plugin - FreeDV RADE V2 (Radio Autoencoder) as a protocol plugin.
 *
 * Mode "RADE": receive only in this version.
 *   receive:  8 kHz I/Q (dspserver resamples to rx_rate) -> rade_rx() ->
 *             features -> FARGAN vocoder -> 16 kHz speech audio
 *   transmit: not yet; mic audio is ignored and the plugin finishes at once
 *
 * The RADE library is the C port, freedv/rade_c (librade and rade_api.h).
 * Speech synthesis uses Opus's FARGAN (dnn/fargan.h), built by rade_c.
 *
 *   rade_plugin [-s dspserver_host] [-p port] [-v]
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <signal.h>
#include <unistd.h>

#include "plugin_client.h"
#include "rade_api.h"
#include "rade_dsp.h"
#include "fargan.h"
#include "lpcnet.h"
#include "reporter.h"
#include "rade_text.h"

#include <ctype.h>

#define RX_RATE         RADE_MODEM_SAMPLE_RATE      /* 8000 */
#define SPEECH_RATE     RADE_FS_SPEECH              /* 16000 */
#define MAX_STREAMS     64
#define AUDIO_QUEUE     (SPEECH_RATE * 2)           /* two seconds */
#define STATUS_EVERY    (RX_RATE / 2)               /* IQ samples between panel updates */
/* Mix-down applied to the I/Q before the modem.  0 is the value that decodes
   the live signal; it is not yet known whether the 1500 Hz offset is needed. */

/* Settings from the panel.  The defaults are used until QtRadio sends the saved values. */
static struct
{
    double gain;                            /* RX input multiplier, "gain" spin */
    double txgain;                          /* TX mic multiplier, "txgain" spin in percent / 100 */
    double outgain;                         /* speech output multiplier, "outgain" spin in percent / 100 */
    bool   rep_on;                          /* "reporter" check: report to FreeDV Reporter while RADE runs */
    char   call[16];                        /* "call" text */
    char   grid[16];                        /* "grid" text */
    bool   rade_v2;                         /* "version" combo: V2 instead of V1 */
} cfg = { 10000.0, 1.0, 1.0, false, "", "", false };

static const char *XML =
    "<plugin name=\"rade\" version=\"1\" title=\"FreeDV RADE\">\n"
    "  <mode name=\"RADE\" rx_rate=\"8000\" audio_rate=\"16000\" tx_rate=\"8000\" mic_rate=\"16000\"\n"
    "        filter_low=\"200\" filter_high=\"3000\" tx_tail_ms=\"500\"/>\n"
    "  <mode name=\"RADE-LSB\" rx_rate=\"8000\" audio_rate=\"16000\" tx_rate=\"8000\" mic_rate=\"16000\"\n"
    "        filter_low=\"-3000\" filter_high=\"-200\" tx_tail_ms=\"500\"/>\n"
    "  <panel>\n"
    "    <combo  key=\"version\" label=\"RADE version\" items=\"V1,V2\" default=\"V1\" persist=\"1\"/>\n"
    "    <spin   key=\"gain\"   label=\"RX gain\" min=\"1\" max=\"100000\" default=\"10000\" persist=\"1\"/>\n"
    "    <spin   key=\"txgain\" label=\"TX mic gain (%)\" min=\"10\" max=\"400\" default=\"100\" persist=\"1\"/>\n"
    "    <spin   key=\"outgain\" label=\"Speech output gain (%)\" min=\"10\" max=\"1000\" default=\"100\" persist=\"1\"/>\n"
    "    <check  key=\"reporter\" label=\"FreeDV Reporter (qso.freedv.org)\" default=\"0\" persist=\"1\"/>\n"
    "    <text   key=\"call\" label=\"Callsign\" max=\"12\" persist=\"1\"/>\n"
    "    <text   key=\"grid\" label=\"Grid square\" max=\"6\" persist=\"1\"/>\n"
    "    <text   key=\"message\" label=\"Status message\" max=\"64\" persist=\"1\"/>\n"
    "    <status key=\"version\" label=\"Version\"/>\n"
    "    <status key=\"sync\" label=\"Sync\"/>\n"
    "    <status key=\"foff\" label=\"Freq offset\"/>\n"
    "    <meter  key=\"snrbar\" label=\"SNR\" min=\"-10\" max=\"20\" unit=\"dB\"/>\n"
    "    <log    key=\"log\" label=\"Events\" lines=\"4\"/>\n"
    "  </panel>\n"
    "</plugin>\n";

typedef struct
{
    bool        active;
    bool        tx;
    bool        lsb;                        /* RADE-LSB mode: signal is at negative frequency */
    struct rade *r;
    int         nin_max;
    int         n_feat;                     /* floats per decoded feature frame, rade_n_features_in_out() */

    /* input FIFO of 8 kHz I/Q waiting for rade_rx() */
    RADE_COMP  *fifo;
    int         fifo_cap;
    int         fifo_len;
    RADE_COMP  *rx_buf;

    /* FARGAN vocoder, warmed up on the first 5 frames */
    FARGANState *fargan;
    bool        fargan_ready;
    int         cont_frames;
    float      *cont_buf;                   /* 5 * RADE_NB_TOTAL_FEATURES */
    float      *feat;                       /* rade_rx() output */
    float      *eoo;                        /* rade_rx() end-of-over output, rade_n_eoo_bits() floats */
    rade_text_t text_tx;                    /* end-of-over callsign encoder */
    rade_text_t text_rx;                    /* end-of-over callsign decoder */
    char        eoo_text[16];               /* callsign decoded by on_eoo_text(), "" if none */

    /* speech out: ring buffer at 16 kHz */
    float      *aq;
    int         aq_head, aq_count;

    /* carrier mix-down: phase of the oscillator, radians */

    /* transmit: LPCNet features from the mic, 12 feature frames per RADE frame */
    LPCNetEncState *enc;
    float      *tx_feat;                    /* rade_tx() input, n_feat floats */
    int         tx_feat_idx;
    int         frames_per_mf;
    float       tx_pcm[LPCNET_FRAME_SIZE];
    int         tx_pcm_n;
    RADE_COMP  *tx_out;                     /* rade_tx() output */
    float      *tx_iq;                      /* interleaved I/Q for plugin_send_txiq() */
    RADE_COMP  *tx_eoo;                     /* rade_tx_eoo() output: end-of-over frame */
    float      *tx_eoo_iq;                  /* the same as interleaved I/Q */
    int         tx_frames;                  /* RADE frames sent since keying; 0 = no EOO */

    /* panel */
    bool        last_sync;
    long        iq_since_status;
    double      snr_sum;
    int         snr_n;
    char        rx_call[16];                /* last callsign heard in this sync, for the reporter; "" when none */
} STREAM;

static PLUGIN_CONN *conn;
static STREAM       st[MAX_STREAMS];
static bool         verbose = false;
static volatile bool stop = false;


static void aq_push(STREAM *s, const float *x, int n)
{
    for (int k = 0; k < n; k++)
    {
        if (s->aq_count == AUDIO_QUEUE)           /* full: drop the oldest */
        {
            s->aq_head = (s->aq_head + 1) % AUDIO_QUEUE;
            s->aq_count--;
        }
        s->aq[(s->aq_head + s->aq_count) % AUDIO_QUEUE] = x[k];
        s->aq_count++;
    }
} // end aq_push


/* Speech for n output samples: queued audio, silence where none is ready
   yet (the modem is not in sync, or the vocoder is still warming up). */
static void aq_pop(STREAM *s, float *out, int n)
{
    for (int k = 0; k < n; k++)
    {
        if (s->aq_count > 0)
        {
            out[k] = s->aq[s->aq_head];
            s->aq_head = (s->aq_head + 1) % AUDIO_QUEUE;
            s->aq_count--;
        }
        else
            out[k] = 0.0f;
    }
} // end aq_pop


/* One decoded feature frame -> 10 ms of speech, after the FARGAN warm-up. */
static void handle_features(STREAM *s, const float *feat)
{
    if (!s->fargan_ready)
    {
        memcpy(&s->cont_buf[s->cont_frames * RADE_NB_TOTAL_FEATURES], feat,
               (size_t)RADE_NB_TOTAL_FEATURES * sizeof(float));
        if (++s->cont_frames >= 5)
        {
            /* fargan_cont() takes the features packed at NB_FEATURES stride,
               as lpcnet_demo and rade_rx_wav do */
            float packed[5 * NB_FEATURES];
            float zeros[FARGAN_CONT_SAMPLES];
            for (int i = 0; i < 5; i++)
                memcpy(&packed[i * NB_FEATURES], &s->cont_buf[i * RADE_NB_TOTAL_FEATURES],
                       (size_t)NB_FEATURES * sizeof(float));
            memset(zeros, 0, sizeof(zeros));
            fargan_cont(s->fargan, zeros, packed);
            s->fargan_ready = true;
        }
        return;
    }

    float pcm[LPCNET_FRAME_SIZE];
    fargan_synthesize(s->fargan, pcm, feat);
    aq_push(s, pcm, LPCNET_FRAME_SIZE);
} // end handle_features


static void on_accept(void *user, const char *text)
{
    (void)user;
    if (verbose)
        fprintf(stderr, "rade_plugin: accepted by dspserver:\n%s", text);
} // end on_accept


/* ---------------------------------------------------- FreeDV Reporter */

/* the stream the reporter's log lines go to: the first one running */
static int rep_stream = 0;

static int first_active(void)
{
    for (int i = 0; i < MAX_STREAMS; i++)
        if (st[i].active)
            return i;
    return -1;
} // end first_active

/* 3 to 12 letters, digits or '/' (what FreeDV Reporter takes) */
static bool valid_call(const char *c)
{
    size_t n = strlen(c);

    if (n < 3 || n > 12)
        return false;
    for (size_t i = 0; i < n; i++)
        if (!isalnum((unsigned char)c[i]) && c[i] != '/')
            return false;
    return true;
} // end valid_call

/* End-of-over callsign: the RADE text codec (rade_text.c), the LDPC-coded,
 * CRC-8 protected format the other RADE clients use on air. Longer
 * callsigns are cut to EOO_CALL_MAX characters by the codec. */
#define EOO_CALL_MAX 8

/* rade_text_rx() calls this only when the CRC passes; s is the STREAM */
static void on_eoo_text(rade_text_t rt, const char *txt, int len, void *state)
{
    STREAM *s = (STREAM *)state;

    (void)rt;
    if (len < 0)
        len = 0;
    if (len > EOO_CALL_MAX)
        len = EOO_CALL_MAX;
    memcpy(s->eoo_text, txt, (size_t)len);
    s->eoo_text[len] = '\0';
} // end on_eoo_text

/* a callsign decoded from the EOO bits: a valid callsign with at least one
 * letter and one digit, which rules out most noise decodes */
static bool heard_call(const char *c)
{
    bool letter = false, digit = false;

    if (!valid_call(c))
        return false;
    for (const char *p = c; *p != '\0'; p++)
    {
        letter |= isalpha((unsigned char)*p) != 0;
        digit |= isdigit((unsigned char)*p) != 0;
    }
    return letter && digit;
} // end heard_call

/* a Maidenhead locator of 4 or 6 characters: AA00 or AA00aa */
static bool valid_grid(const char *g)
{
    size_t n = strlen(g);

    if (n != 4 && n != 6)
        return false;
    if (toupper((unsigned char)g[0]) < 'A' || toupper((unsigned char)g[0]) > 'R')
        return false;
    if (toupper((unsigned char)g[1]) < 'A' || toupper((unsigned char)g[1]) > 'R')
        return false;
    if (!isdigit((unsigned char)g[2]) || !isdigit((unsigned char)g[3]))
        return false;
    if (n == 6 && (toupper((unsigned char)g[4]) < 'A' || toupper((unsigned char)g[4]) > 'X' ||
                   toupper((unsigned char)g[5]) < 'A' || toupper((unsigned char)g[5]) > 'X'))
        return false;
    return true;
} // end valid_grid

static void reporter_log(const char *text)
{
    if (conn != NULL)
        plugin_status(conn, rep_stream, "log=%s\n", text);
} // end reporter_log

/* the reporter runs while the check is on, the callsign and grid are good and
   a RADE stream is running; otherwise it is stopped */
static void apply_reporter(void)
{
    int first = first_active();
    bool valid = valid_call(cfg.call) && valid_grid(cfg.grid);
    char call[16], grid[16];

    if (!cfg.rep_on || first < 0)
    {
        reporter_stop();
        return;
    }
    if (cfg.rade_v2)
    {
        /* FreeDV Reporter's mode name is known for V1 only (RADEV1) */
        rep_stream = first;
        reporter_log("reporter: no FreeDV Reporter mode for RADE V2 yet");
        reporter_stop();
        return;
    }
    if (!valid)
    {
        rep_stream = first;
        reporter_log("reporter: needs a callsign and a grid square");
        reporter_stop();
        return;
    }
    /* callsign upper case; grid field letters upper, subsquare letters lower */
    size_t cn = strlen(cfg.call), gn = strlen(cfg.grid);
    for (size_t i = 0; i < cn; i++)
        call[i] = (char)toupper((unsigned char)cfg.call[i]);
    call[cn] = '\0';
    for (size_t i = 0; i < gn; i++)
        grid[i] = (char)((i < 2) ? toupper((unsigned char)cfg.grid[i])
                       : (i >= 4) ? tolower((unsigned char)cfg.grid[i]) : cfg.grid[i]);
    grid[gn] = '\0';
    rep_stream = first;
    reporter_start(call, grid, reporter_log);
} // end apply_reporter


static void on_start(void *user, int stream, bool tx, const char *mode)
{
    (void)user;
    if (stream < 0 || stream >= MAX_STREAMS)
        return;
    STREAM *s = &st[stream];
    if (s->active)
        return;

    s->tx = tx;
    s->lsb = (mode != NULL && strcmp(mode, "RADE-LSB") == 0);
    s->nin_max = 0;
    /* the "version" combo on the panel: V1 (what the transmitters in use send) or V2 */
    {
        int rade_flags = RADE_VERBOSE_0;
        if (cfg.rade_v2)
            rade_flags |= RADE_MODE_V2;
        s->r = rade_open("", rade_flags);
    }
    if (!s->r)
    {
        fprintf(stderr, "rade_plugin: rade_open failed\n");
        return;
    }
    s->nin_max = rade_nin_max(s->r);
    s->n_feat = rade_n_features_in_out(s->r);

    s->fifo_cap = s->nin_max * 8;
    s->fifo = malloc(sizeof(RADE_COMP) * s->fifo_cap);
    s->rx_buf = malloc(sizeof(RADE_COMP) * s->nin_max);
    s->fargan = malloc(sizeof(FARGANState));
    s->cont_buf = malloc(sizeof(float) * 5 * RADE_NB_TOTAL_FEATURES);
    s->feat = malloc(sizeof(float) * s->n_feat);
    /* rade_rx() copies the end-of-over symbols here, so it must not be NULL */
    s->eoo = malloc(sizeof(float) * (rade_n_eoo_bits(s->r) + 1));
    s->aq = malloc(sizeof(float) * AUDIO_QUEUE);
    if (!s->fifo || !s->rx_buf || !s->fargan || !s->cont_buf || !s->feat || !s->eoo || !s->aq)
    {
        fprintf(stderr, "rade_plugin: out of memory\n");
        return;
    }
    /* separate codec objects for TX and RX, so they never share state */
    s->text_tx = rade_text_create();
    s->text_rx = rade_text_create();
    rade_text_set_rx_callback(s->text_rx, on_eoo_text, s);
    if (tx)
    {
        s->frames_per_mf = s->n_feat / RADE_NB_TOTAL_FEATURES;
        s->tx_feat = malloc(sizeof(float) * s->n_feat);
        s->tx_out = malloc(sizeof(RADE_COMP) * rade_n_tx_out(s->r));
        s->tx_iq = malloc(sizeof(float) * 2 * rade_n_tx_out(s->r));
        s->tx_eoo = malloc(sizeof(RADE_COMP) * rade_n_tx_eoo_out(s->r));
        s->tx_eoo_iq = malloc(sizeof(float) * 2 * rade_n_tx_eoo_out(s->r));
        s->enc = lpcnet_encoder_create();
        if (!s->tx_feat || !s->tx_out || !s->tx_iq || !s->tx_eoo || !s->tx_eoo_iq ||
            !s->enc || s->frames_per_mf < 1)
        {
            fprintf(stderr, "rade_plugin: transmit setup failed\n");
            return;
        }
    }
    fargan_init(s->fargan);
    s->fifo_len = 0;
    s->fargan_ready = false;
    s->cont_frames = 0;
    s->aq_head = s->aq_count = 0;
    s->last_sync = false;
    s->iq_since_status = 0;
    s->snr_sum = 0.0;
    s->snr_n = 0;
    s->tx_feat_idx = 0;
    s->tx_pcm_n = 0;
    s->active = true;
    apply_reporter();

    plugin_status(conn, stream, "version=%s\n", cfg.rade_v2 ? "RADE V2" : "RADE V1");
    plugin_status(conn, stream, "log=stream %d: %s %s\n", stream, tx ? "transmit" : "receive", mode);
} // end on_start


static void free_stream(STREAM *s)
{
    if (s->r)
        rade_close(s->r);
    free(s->fifo);
    free(s->rx_buf);
    free(s->fargan);
    free(s->cont_buf);
    free(s->feat);
    if (s->text_tx)
        rade_text_destroy(s->text_tx);
    if (s->text_rx)
        rade_text_destroy(s->text_rx);
    free(s->eoo);
    free(s->aq);
    if (s->enc)
        lpcnet_encoder_destroy(s->enc);
    free(s->tx_feat);
    free(s->tx_out);
    free(s->tx_iq);
    free(s->tx_eoo);
    free(s->tx_eoo_iq);
    memset(s, 0, sizeof(*s));
} // end free_stream


static void on_stop(void *user, int stream)
{
    (void)user;
    if (stream >= 0 && stream < MAX_STREAMS && st[stream].active)
        free_stream(&st[stream]);
    apply_reporter();
    if (verbose)
        fprintf(stderr, "rade_plugin: stream %d stopped\n", stream);
} // end on_stop


/* DEBUG: little-endian helpers and a WAV header for the RADE_DUMP file */
static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static void put16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static void dump_header(FILE *f, long n)
{
    uint8_t h[44];

    memcpy(h, "RIFF", 4);
    put32(h + 4, 36u + (uint32_t)(n * 2));
    memcpy(h + 8, "WAVEfmt ", 8);
    put32(h + 16, 16);
    put16(h + 20, 1);                       /* PCM */
    put16(h + 22, 1);                       /* mono */
    put32(h + 24, RX_RATE);
    put32(h + 28, RX_RATE * 2);
    put16(h + 32, 2);
    put16(h + 34, 16);
    memcpy(h + 36, "data", 4);
    put32(h + 40, (uint32_t)(n * 2));
    fseek(f, 0, SEEK_SET);
    fwrite(h, 1, sizeof(h), f);
    fseek(f, 0, SEEK_END);
    fflush(f);
}

static void on_rxiq(void *user, int stream, const float *iq, int n)
{
    STREAM *s;
    float audio[2 * 4096];

    (void)user;
    if (stream < 0 || stream >= MAX_STREAMS || !st[stream].active || st[stream].tx)
        return;
    s = &st[stream];
    if (n > 4096)
        n = 4096;

    /* DEBUG: one line about every two seconds of I/Q at 8 kHz */
    static long dbg_iq = 0, dbg_iq_next = 0;
    dbg_iq += n;
    if (dbg_iq >= dbg_iq_next)
    {
        fprintf(stderr, "rade dbg: stream %d iq total %ld fifo %d\n", stream, dbg_iq, s->fifo_len);
        dbg_iq_next = dbg_iq + 16000;
    }

    /* RADE_DUMP=file (debug): the modem input as 16-bit WAV, for rade_rx_wav */
    static FILE *dump_fp = NULL;
    static long dump_samples = 0;
    static bool dump_done = false;
    if (!dump_done)
    {
        const char *e = getenv("RADE_DUMP");
        if (e)
        {
            dump_fp = fopen(e, "wb");
            if (dump_fp)
                dump_header(dump_fp, 0);
        }
        dump_done = true;
    }

    /* The real part of the I/Q input is the received audio (8 kHz); it goes
       into the FIFO and the oldest sample is dropped if it would overflow.
       LSB needs no conjugation: the real part is the same either way. */
    for (int k = 0; k < n; k++)
    {
        double i = iq[2 * k] * cfg.gain;
        if (s->fifo_len == s->fifo_cap)
        {
            memmove(s->fifo, &s->fifo[1], sizeof(RADE_COMP) * (s->fifo_cap - 1));
            s->fifo_len--;
        }
        s->fifo[s->fifo_len].real = (float)i;
        s->fifo[s->fifo_len].imag = 0.0f;
        s->fifo_len++;
    }

    /* run the modem on every block rade_nin() asks for */
    while (1)
    {
        int nin = rade_nin(s->r);
        if (s->fifo_len < nin)
            break;

        memcpy(s->rx_buf, s->fifo, sizeof(RADE_COMP) * nin);
        memmove(s->fifo, &s->fifo[nin], sizeof(RADE_COMP) * (s->fifo_len - nin));
        s->fifo_len -= nin;

        /* DEBUG: RADE_DUMP keeps exactly what the modem gets, as 16-bit WAV.
           rade_rx_wav reads float = int16 * 2/16384, so int16 = float * 8192 */
        /* DEBUG: level of what the modem gets, from the floats (no rounding) */
        static double lvl_sumsq = 0.0, lvl_peak = 0.0;
        static long lvl_n = 0;
        for (int k = 0; k < nin; k++)
        {
            double re = s->rx_buf[k].real, im = s->rx_buf[k].imag;
            lvl_sumsq += re * re + im * im;
            if (fabs(re) > lvl_peak) lvl_peak = fabs(re);
            if (fabs(im) > lvl_peak) lvl_peak = fabs(im);
        }
        lvl_n += nin;

        if (dump_fp)
        {
            int16_t out[nin];
            for (int k = 0; k < nin; k++)
            {
                float v = s->rx_buf[k].real * 8192.0f;
                if (v > 32767.0f)  v = 32767.0f;
                if (v < -32768.0f) v = -32768.0f;
                out[k] = (int16_t)lrintf(v);
            }
            fwrite(out, sizeof(int16_t), nin, dump_fp);
            dump_samples += nin;
        }

        int has_eoo = 0;
        int n_out = rade_rx(s->r, s->feat, &has_eoo, s->eoo, s->rx_buf);
        if (has_eoo)
        {
            /* the sender's callsign is in the end-of-over bits: decode it
               (on_eoo_text() gets it if the CRC passes) and report it as
               heard, with the SNR of this over */
            plugin_status(conn, stream, "log=end of over\n");
            s->eoo_text[0] = '\0';
            rade_text_rx(s->text_rx, s->eoo, rade_n_eoo_bits(s->r) / 2);
            {
                /* DEBUG: what the callsign decoder was given */
                int ne = rade_n_eoo_bits(s->r);
                double e = 0.0;
                for (int k = 0; k < ne; k++)
                    e += (double)s->eoo[k] * s->eoo[k];
                fprintf(stderr, "rade eoo dbg: n_eoo %d rms %.3f first %.2f %.2f %.2f %.2f text '%s'\n",
                        ne, ne > 0 ? sqrt(e / ne) : 0.0,
                        s->eoo[0], s->eoo[1], s->eoo[2], s->eoo[3], s->eoo_text);
            }
            if (s->eoo_text[0] != '\0' && heard_call(s->eoo_text))
            {
                int snr = rade_snrdB_3k_est(s->r);

                reporter_report_rx(s->eoo_text, snr);
                snprintf(s->rx_call, sizeof(s->rx_call), "%s", s->eoo_text);
                plugin_status(conn, stream, "log=heard %s, SNR %d dB\n", s->eoo_text, snr);
            }
        }
        /* DEBUG: every 100 modem calls */
        static long dbg_rx = 0;
        if (++dbg_rx % 100 == 0)
        {
            fprintf(stderr, "rade dbg: rade_rx calls %ld  n_out %d  sync %d  nin %d  mistune %d  foff %.1f  in rms %.3g peak %.3g\n",
                    dbg_rx, n_out, rade_sync(s->r), nin, rade_mistune(s->r), rade_freq_offset(s->r),
                    lvl_n ? sqrt(lvl_sumsq / (double)lvl_n) : 0.0, lvl_peak);
            lvl_sumsq = 0.0;
            lvl_peak = 0.0;
            lvl_n = 0;
            if (dump_fp)
                dump_header(dump_fp, dump_samples);
        }
        if (n_out > 0)
        {
            s->snr_sum += rade_snrdB_3k_est(s->r);
            s->snr_n++;
            for (int fi = 0; fi + RADE_NB_TOTAL_FEATURES <= n_out; fi += RADE_NB_TOTAL_FEATURES)
                handle_features(s, &s->feat[fi]);
        }
    }

    /* speech out at 2x the I/Q rate */
    aq_pop(s, audio, 2 * n);

    /* speech level: the panel gain, clamped to full scale; the level is
       logged about every two seconds so the gain can be set by eye */
    static double out_sumsq = 0.0;
    static float out_peak = 0.0f;
    static long out_n = 0, out_calls = 0;
    for (int k = 0; k < 2 * n; k++)
    {
        float v = (float)(audio[k] * cfg.outgain);
        if (v > 1.0f)  v = 1.0f;
        if (v < -1.0f) v = -1.0f;
        audio[k] = v;
        out_sumsq += (double)v * v;
        if (fabsf(v) > out_peak) out_peak = fabsf(v);
    }
    out_n += 2 * n;
    if (++out_calls % 100 == 0)
    {
        fprintf(stderr, "rade out: rms %.4f peak %.4f gain %.0f%%\n",
                out_n ? sqrt(out_sumsq / (double)out_n) : 0.0, out_peak, cfg.outgain * 100.0);
        out_sumsq = 0.0;
        out_peak = 0.0f;
        out_n = 0;
    }
    plugin_send_audio(conn, stream, audio, 2 * n);

    /* panel and log, about twice a second */
    s->iq_since_status += n;
    if (s->iq_since_status >= STATUS_EVERY)
    {
        s->iq_since_status = 0;
        bool sync = rade_sync(s->r) != 0;
        float snr = s->snr_n ? (float)(s->snr_sum / s->snr_n) : 0.0f;
        s->snr_sum = 0.0;
        s->snr_n = 0;

        if (sync != s->last_sync)
        {
            plugin_status(conn, stream, "log=%s\n", sync ? "sync" : "lost sync");
            s->last_sync = sync;
        }
        if (!sync)
            s->rx_call[0] = '\0';
        if (stream == rep_stream)
            reporter_rx_state(sync, s->rx_call, (int)rade_snrdB_3k_est(s->r));
        if (sync)
            plugin_status(conn, stream, "sync=%s\nfoff=%.1f Hz\nsnrbar=%.1f\n",
                          "in sync", rade_freq_offset(s->r), snr);
        else
            plugin_status(conn, stream, "sync=%s\nfoff=\nsnrbar=%d\n", "searching", -10);
    }
} // end on_rxiq


static void on_mic(void *user, int stream, const float *audio, int n)
{
    (void)user;
    if (stream < 0 || stream >= MAX_STREAMS)
        return;
    STREAM *s = &st[stream];
    if (!s->active || !s->tx || !s->enc)
        return;

    const float tx_gain = (float)cfg.txgain;

    for (int i = 0; i < n; i++)
    {
        s->tx_pcm[s->tx_pcm_n++] = audio[i];
        if (s->tx_pcm_n < LPCNET_FRAME_SIZE)
            continue;
        s->tx_pcm_n = 0;

        /* 10 ms of 16 kHz speech -> int16 -> one LPCNet feature frame */
        opus_int16 pcm[LPCNET_FRAME_SIZE];
        for (int j = 0; j < LPCNET_FRAME_SIZE; j++)
        {
            float v = s->tx_pcm[j] * tx_gain * 32768.0f;
            if (v > 32767.0f)
                v = 32767.0f;
            if (v < -32767.0f)
                v = -32767.0f;
            pcm[j] = (opus_int16)floor(0.5 + (double)v);
        }
        /* arch 0: portable C path, no CPU-specific code needed here */
        lpcnet_compute_single_frame_features(s->enc, pcm,
            &s->tx_feat[s->tx_feat_idx * RADE_NB_TOTAL_FEATURES], 0);
        s->tx_feat_idx++;

        /* a full RADE frame: modulate and send to dspserver */
        if (s->tx_feat_idx >= s->frames_per_mf)
        {
            s->tx_feat_idx = 0;
            int nout = rade_tx(s->r, s->tx_out, s->tx_feat);
            if (nout <= 0)
                continue;
            /* rade_tx() gives an analytic signal (its real part is the audio),
               so sending it as complex I/Q gives a single sideband: positive
               frequencies for USB, and the conjugate for LSB */
            const float qsign = s->lsb ? -1.0f : 1.0f;
            for (int k = 0; k < nout; k++)
            {
                s->tx_iq[2 * k]     = s->tx_out[k].real;
                s->tx_iq[2 * k + 1] = qsign * s->tx_out[k].imag;
            }
            plugin_send_txiq(conn, stream, s->tx_iq, nout);
            s->tx_frames++;
        }
    }
} // end on_mic


/* End of over: the end-of-over frame carries our callsign, so the other
 * station can identify us.  Sent only when speech went out in this over. */
static void send_eoo(STREAM *s, int stream)
{
    char call[EOO_CALL_MAX + 1];
    size_t n = strlen(cfg.call);
    int nbits = s->r ? rade_n_eoo_bits(s->r) : 0;
    float *bits;

    if (s->tx_frames == 0 || s->r == NULL)
        return;
    s->tx_frames = 0;
    if (!valid_call(cfg.call))
        return;
    if (n > EOO_CALL_MAX)
    {
        plugin_status(conn, stream, "log=EOO not sent: callsign longer than %d\n", EOO_CALL_MAX);
        return;
    }
    if (nbits <= 0 || (bits = malloc(sizeof(float) * nbits)) == NULL)
        return;
    for (size_t i = 0; i < n; i++)
        call[i] = (char)toupper((unsigned char)cfg.call[i]);
    call[n] = '\0';
    rade_text_generate_tx_string(s->text_tx, call, (int)n, bits, nbits);
    rade_tx_set_eoo_bits(s->r, bits);
    free(bits);

    int nout = rade_tx_eoo(s->r, s->tx_eoo);
    if (nout <= 0)
        return;
    /* same single-sideband mapping as the speech frames */
    const float qsign = s->lsb ? -1.0f : 1.0f;
    for (int k = 0; k < nout; k++)
    {
        s->tx_eoo_iq[2 * k]     = s->tx_eoo[k].real;
        s->tx_eoo_iq[2 * k + 1] = qsign * s->tx_eoo[k].imag;
    }
    plugin_send_txiq(conn, stream, s->tx_eoo_iq, nout);
    plugin_status(conn, stream, "log=end of over sent as %s\n", call);
} // end send_eoo

static void on_mox(void *user, int stream, bool on)
{
    (void)user;
    reporter_set_tx(on);
    if (stream < 0 || stream >= MAX_STREAMS || !st[stream].active)
        return;
    /* end of over: the EOO frame, then the TX is done */
    if (!on)
    {
        send_eoo(&st[stream], stream);
        plugin_send_txdone(conn, stream);
    }
} // end on_mox


static void on_setting(void *user, int stream, const char *key, const char *value)
{
    (void)user; (void)stream;
    if (key == NULL || value == NULL)
        return;
    /* DEBUG: confirms that panel settings reach the plugin */
    fprintf(stderr, "rade setting: %s=%s\n", key, value);
    if (strcmp(key, "gain") == 0)
        cfg.gain = atof(value);
    else if (strcmp(key, "txgain") == 0)
        cfg.txgain = atof(value) / 100.0;
    else if (strcmp(key, "outgain") == 0)
        cfg.outgain = atof(value) / 100.0;
    else if (strcmp(key, "reporter") == 0)
    {
        cfg.rep_on = atoi(value) != 0;
        apply_reporter();
    }
    else if (strcmp(key, "call") == 0)
    {
        snprintf(cfg.call, sizeof(cfg.call), "%s", value);
        apply_reporter();
    }
    else if (strcmp(key, "grid") == 0)
    {
        snprintf(cfg.grid, sizeof(cfg.grid), "%s", value);
        apply_reporter();
    }
    else if (strcmp(key, "version") == 0)
    {
        bool v2 = strcmp(value, "V2") == 0;
        if (v2 == cfg.rade_v2)
            return;
        cfg.rade_v2 = v2;
        /* the modem changes: restart the streams that are running */
        for (int i = 0; i < MAX_STREAMS; i++)
        {
            if (!st[i].active)
                continue;
            bool was_tx = st[i].tx;
            free_stream(&st[i]);
            on_start(NULL, i, was_tx, "RADE");
        }
    }
    else if (strcmp(key, "message") == 0)
        reporter_set_message(value);
    else if (strcmp(key, "freq") == 0)
        reporter_set_freq(atoll(value));
    /* a zero or negative gain would stop the modem input, so keep the default */
    if (cfg.gain <= 0.0)
        cfg.gain = 10000.0;
    if (cfg.txgain <= 0.0)
        cfg.txgain = 1.0;
} // end on_setting


static void on_sig(int sig)
{
    (void)sig;
    stop = true;
} // end on_sig


int main(int argc, char *argv[])
{
    const char *host = "127.0.0.1";
    int port = PLUGIN_PORT;
    int opt;

    while ((opt = getopt(argc, argv, "s:p:v")) != -1)
    {
        switch (opt)
        {
        case 's': host = optarg; break;
        case 'p': port = atoi(optarg); break;
        case 'v': verbose = true; break;
        default:
            fprintf(stderr, "usage: rade_plugin [-s dspserver_host] [-p port] [-v]\n");
            return 1;
        }
    }

    signal(SIGINT, on_sig);
    signal(SIGTERM, on_sig);
    rade_initialize();

    conn = plugin_open(host, port, XML);
    if (!conn)
    {
        fprintf(stderr, "rade_plugin: can't connect to dspserver at %s:%d\n", host, port);
        rade_finalize();
        return 1;
    }

    PLUGIN_CALLBACKS cb = {
        .accept  = on_accept,
        .start   = on_start,
        .stop    = on_stop,
        .rxiq    = on_rxiq,
        .mic     = on_mic,
        .setting = on_setting,
        .mox     = on_mox,
    };

    plugin_run(conn, &cb, NULL, &stop);

    for (int i = 0; i < MAX_STREAMS; i++)
        if (st[i].active)
            free_stream(&st[i]);
    reporter_stop();
    plugin_close(conn);
    rade_finalize();
    return 0;
}
