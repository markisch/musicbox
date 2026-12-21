/* Optional debug logging, see log.h. */

#include "log.h"

#include <stdarg.h>

void
log_init(Logger *logger, FILE *out)
{
	logger->out = out;
	logger->seen_assumptions = 0;
}

void
log_event(Logger *logger, const char *fmt, ...)
{
	va_list args;

	if (logger == NULL || logger->out == NULL)
		return;
	va_start(args, fmt);
	vfprintf(logger->out, fmt, args);
	va_end(args);
	fputc('\n', logger->out);
	fflush(logger->out);
}

void
log_assumptions(Logger *logger, uint32_t *new_mask)
{
	uint32_t fresh;
	int number;

	if (logger == NULL || logger->out == NULL || new_mask == NULL)
		return;
	fresh = *new_mask & ~logger->seen_assumptions;
	logger->seen_assumptions |= fresh;
	*new_mask = 0;
	for (number = 1; number < 32; number++) {
		if (fresh & ((uint32_t)1 << number))
			fprintf(logger->out, "first use of assumption %d\n", number);
	}
	if (fresh != 0)
		fflush(logger->out);
}
