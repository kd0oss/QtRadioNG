/*
 * FreeDV Reporter client for the RADE plugin: the public station map at
 * qso.freedv.org.  Socket.IO 4 over a TLS websocket, on its own thread.
 * The protocol is the one of FreeDV's own client (freedv-backend,
 * src/reporting/FreeDVReporter.cpp).
 */

#ifndef RADE_REPORTER_H
#define RADE_REPORTER_H

#include <stdbool.h>

/* Receives one line of status for the panel log (no newline) */
typedef void (*reporter_log_fn)(const char *text);

/* Connects with this station's callsign and grid square (both already
 * checked by the caller).  Calling it again with the same station does
 * nothing; a different one restarts the connection.  false when it cannot
 * run (no OpenSSL in this build, or no thread). */
bool reporter_start(const char *call, const char *grid, reporter_log_fn log);

/* Disconnects and waits for the thread to end.  Safe to call when stopped. */
void reporter_stop(void);

bool reporter_running(void);

/* The state the reporter sends.  The values are kept across restarts and
 * sent at once when connected, and on every change after that. */
void reporter_set_freq(long long hz);
void reporter_set_tx(bool on);
void reporter_set_message(const char *text);

#endif /* RADE_REPORTER_H */
