// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * Host-side regression test for the interrupt mode's bounce guard
 * (rocknix-joypad-debounce.h), as rocknix-singleadc-joypad.c drives it: an
 * edge interrupt calls jp_db_edge(), a report starts the lockout timer, and
 * the timer calls jp_db_lock_end() with the pin as it is then, a report there
 * starting the timer again.
 *
 * Build/run:
 *   cc -std=c99 -Wall -Wextra -Werror -O2 debounce-test.c -o /tmp/debounce-test
 *   /tmp/debounce-test
 */
#include <stdio.h>

#include "rocknix-joypad-debounce.h"

static int failures;

#define CHECK(cond, ...) do { \
	if (!(cond)) { \
		failures++; \
		printf("FAIL %s:%d: ", __FILE__, __LINE__); \
		printf(__VA_ARGS__); \
		printf("\n"); \
	} \
} while (0)

/* the pin: a list of (time in us, level) changes, each an edge interrupt */
struct edge { long t; int level; };

/* what the driver reported: time and level */
struct report { long t; int level; };

/*
 * Run a button through a timeline of edges with a lockout of lock_us, until
 * end_us.  The lockout timer fires at its exact time (an hrtimer).  Returns
 * the number of reports written to out.
 */
static int simulate(const struct edge *edges, int n, long lock_us, long end_us, struct report *out, int max)
{
	struct jp_db d;
	int level = 0, i = 0, nr = 0;
	long timer = -1;	/* when the lockout ends, -1 none */

	jp_db_reset(&d, 0);
	for (;;) {
		long next_edge = i < n ? edges[i].t : -1;
		long t;

		/* the earlier of the next edge and the timer (the timer first at a tie: it was set before) */
		if (timer >= 0 && (next_edge < 0 || timer <= next_edge)) {
			t = timer;
			if (t > end_us)
				break;
			timer = -1;
			if (jp_db_lock_end(&d, level)) {
				if (nr < max)
					out[nr] = (struct report){ t, d.reported };
				nr++;
				timer = t + lock_us;
			}
		} else if (next_edge >= 0) {
			t = next_edge;
			if (t > end_us)
				break;
			level = edges[i++].level;
			if (jp_db_edge(&d, level)) {
				if (nr < max)
					out[nr] = (struct report){ t, d.reported };
				nr++;
				timer = t + lock_us;
			}
		} else {
			break;
		}
	}
	return nr;
}

static void expect(const char *name, const struct edge *edges, int n, long lock_us,
		   const struct report *want, int nwant)
{
	struct report got[32];
	int nr = simulate(edges, n, lock_us, 1000000, got, 32);

	CHECK(nr == nwant, "%s: %d reports, wanted %d", name, nr, nwant);
	for (int i = 0; i < nr && i < nwant; i++)
		CHECK(got[i].t == want[i].t && got[i].level == want[i].level,
		      "%s: report %d at %ld us level %d, wanted %ld us level %d",
		      name, i, got[i].t, got[i].level, want[i].t, want[i].level);
}

int main(void)
{
	/* a press that bounces for 1.5 ms: one press, at the first edge */
	{
		const struct edge e[] = { {1000, 1}, {1200, 0}, {1400, 1}, {1900, 0}, {2500, 1} };
		const struct report w[] = { {1000, 1} };
		expect("bouncing press", e, 5, 5000, w, 1);
	}
	/* the same press, then a release that bounces: one release, at its first edge */
	{
		const struct edge e[] = { {1000, 1}, {1300, 0}, {1600, 1},
					  {100000, 0}, {100200, 1}, {100500, 0} };
		const struct report w[] = { {1000, 1}, {100000, 0} };
		expect("bouncing release", e, 6, 5000, w, 2);
	}
	/* a 2 ms tap: the press at once, the release when the lockout ends (not lost: the button isn't left held) */
	{
		const struct edge e[] = { {1000, 1}, {3000, 0} };
		const struct report w[] = { {1000, 1}, {6000, 0} };
		expect("2 ms tap", e, 2, 5000, w, 2);
	}
	/* a tap with a bounce at the release, ending up: one release at the lockout's end */
	{
		const struct edge e[] = { {1000, 1}, {3000, 0}, {3100, 1}, {3300, 0} };
		const struct report w[] = { {1000, 1}, {6000, 0} };
		expect("bouncy short tap", e, 4, 5000, w, 2);
	}
	/* a button held for a second: one press, no repeats */
	{
		const struct edge e[] = { {1000, 1} };
		const struct report w[] = { {1000, 1} };
		expect("held", e, 1, 5000, w, 1);
	}
	/* a glitch that is back before the lockout ends: a press, then a release at the lockout's end */
	{
		const struct edge e[] = { {1000, 1}, {1001, 0} };
		const struct report w[] = { {1000, 1}, {6000, 0} };
		expect("glitch", e, 2, 5000, w, 2);
	}
	/* fast taps 20 ms apart: each press and release once, on time */
	{
		const struct edge e[] = { {1000, 1}, {11000, 0}, {21000, 1}, {31000, 0}, {41000, 1}, {51000, 0} };
		const struct report w[] = { {1000, 1}, {11000, 0}, {21000, 1}, {31000, 0}, {41000, 1}, {51000, 0} };
		expect("fast taps", e, 6, 5000, w, 6);
	}
	/* the lockout's length decides: a press 4 ms after a release is on time at 2 ms, late at 5 ms and 10 ms */
	{
		const struct edge e[] = { {1000, 1}, {20000, 0}, {24000, 1} };
		const struct report w2[] = { {1000, 1}, {20000, 0}, {24000, 1} };
		const struct report w5[] = { {1000, 1}, {20000, 0}, {25000, 1} };
		const struct report w10[] = { {1000, 1}, {20000, 0}, {30000, 1} };
		expect("2 ms lockout", e, 3, 2000, w2, 3);
		expect("5 ms lockout", e, 3, 5000, w5, 3);
		expect("10 ms lockout", e, 3, 10000, w10, 3);
	}
	/* a release 7 ms into a 10 ms lockout, pressed again at 9 ms: nothing changed at the lockout's end */
	{
		const struct edge e[] = { {1000, 1}, {8000, 0}, {10000, 1} };
		const struct report w[] = { {1000, 1} };
		expect("changed and back inside the lockout", e, 3, 10000, w, 1);
	}
	/* a failed read is passed as the level last reported: nothing changes, the lockout ends */
	{
		struct jp_db d;

		jp_db_reset(&d, 1);
		CHECK(jp_db_edge(&d, d.reported) == 0, "edge at the reported level reported");
		d.locked = 1;
		CHECK(jp_db_lock_end(&d, d.reported) == 0 && d.locked == 0, "lockout didn't end on an unchanged pin");
	}
	/* the sysfs value is held to 0.5-20 ms */
	CHECK(jp_db_clamp_us(0) == JP_DB_US_MIN, "0 us not clamped");
	CHECK(jp_db_clamp_us(-5) == JP_DB_US_MIN, "negative not clamped");
	CHECK(jp_db_clamp_us(5000) == 5000, "5000 us changed");
	CHECK(jp_db_clamp_us(99999) == JP_DB_US_MAX, "99999 us not clamped");

	if (failures) {
		printf("%d failure(s)\n", failures);
		return 1;
	}
	printf("debounce-test: all checks passed\n");
	return 0;
}
