/* ulog.h — logging for rade_text.c. Prints the codec's CRC lines to stderr
 * (debug build); log_debug stays silent. */
#ifndef ULOG_H
#define ULOG_H

#include <stdio.h>

#define log_info(fmt, ...)  fprintf(stderr, "rade_text: " fmt "\n", ##__VA_ARGS__)
#define log_debug(fmt, ...) ((void)0)

#endif /* ULOG_H */
