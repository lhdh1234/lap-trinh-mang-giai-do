#ifndef CQ_TEST_CHECK_H
#define CQ_TEST_CHECK_H
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Minimal test harness: CHECK records a failure and continues; TEST_END returns the exit code.
 * Tests may be filtered by name: `test_network slow` runs only tests whose name contains "slow". */
static int g_checks, g_failed;
static const char *g_filter;
#define CHECK(cond) do { g_checks++; if (!(cond)) { g_failed++; printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)
#define RUN(fn) do { if (g_filter && !strstr(#fn, g_filter)) break; int before = g_failed; fn(); printf("%-52s %s\n", #fn, g_failed == before ? "ok" : "FAILED"); fflush(stdout); } while (0)
#define TEST_END() do { printf("%d check(s), %d failed\n", g_checks, g_failed); return g_failed ? 1 : 0; } while (0)
#endif
