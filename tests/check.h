/* Minimal check helpers for test programs.  A failed check prints its file and
 * line and increments the failure count, while the test continues.  main()
 * returns check_result(). */

#ifndef CHECK_H
#define CHECK_H

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int check_failures;

#define CHECK(cond) \
	check_true((cond), #cond, __FILE__, __LINE__)

#define CHECK_EQUAL(actual, expected) \
	check_equal((long long)(actual), (long long)(expected), #actual, __FILE__, __LINE__)

#define CHECK_NEAR(actual, expected, tol) \
	check_near((double)(actual), (double)(expected), (double)(tol), #actual, __FILE__, __LINE__)

#define CHECK_STR(actual, expected) \
	check_str((actual), (expected), #actual, __FILE__, __LINE__)

static inline void
check_true(int cond, const char *text, const char *file, int line)
{
	if (cond)
		return;
	fprintf(stderr, "%s:%d: expected %s to be true\n", file, line, text);
	check_failures++;
}

static inline void
check_equal(long long actual, long long expected,
            const char *text, const char *file, int line)
{
	if (actual == expected)
		return;
	fprintf(stderr, "%s:%d: %s is %lld, expected %lld\n",
	        file, line, text, actual, expected);
	check_failures++;
}

static inline void
check_near(double actual, double expected, double tol,
           const char *text, const char *file, int line)
{
	if (fabs(actual - expected) <= tol)
		return;
	fprintf(stderr, "%s:%d: %s is %.6f, expected %.6f (tol %.6f)\n",
	        file, line, text, actual, expected, tol);
	check_failures++;
}

static inline void
check_str(const char *actual, const char *expected,
          const char *text, const char *file, int line)
{
	if (actual != NULL && expected != NULL && strcmp(actual, expected) == 0)
		return;
	fprintf(stderr, "%s:%d: %s is \"%s\", expected \"%s\"\n",
	        file, line, text, actual ? actual : "(null)",
	        expected ? expected : "(null)");
	check_failures++;
}

static inline int
check_result(void)
{
	return check_failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}

#endif
