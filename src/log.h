/* Optional debug logging for protocol events and first-time assumptions. */

#ifndef LOG_H
#define LOG_H

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

typedef struct Logger {
	FILE *out;
	uint32_t seen_assumptions;
} Logger;

void log_init(Logger *logger, FILE *out);
void log_event(Logger *logger, const char *fmt, ...);
void log_assumptions(Logger *logger, uint32_t *new_mask);

#endif
