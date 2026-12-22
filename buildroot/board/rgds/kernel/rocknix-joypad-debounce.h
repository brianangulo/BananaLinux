/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Button debounce for the ROCKNIX single-ADC joypad driver's interrupt mode
 * (Settings > System > Instant buttons).
 *
 * Polled, a press waited for the next poll: the device tree's 5 ms is two
 * 4 ms ticks at CONFIG_HZ=250, so ~4 ms on average and up to ~8 ms.  With an
 * interrupt on each button's edges, the first edge of a change is reported at
 * once and the button is then locked out for a while (the bounce guard), so
 * a contact that bounces counts once.  When the lockout ends the pin is read
 * again: a release (or press) that happened inside the lockout is reported
 * then, and the lockout starts over.  Without that second look, a tap shorter
 * than the lockout would leave the button held.
 *
 * The file deliberately has no kernel dependencies: the same code is built by
 * the host-side regression test (debounce-test.c).  Levels are 0 (up) and 1
 * (pressed); the caller passes a failed read as the level last reported.
 */
#ifndef ROCKNIX_JOYPAD_DEBOUNCE_H
#define ROCKNIX_JOYPAD_DEBOUNCE_H

#define JP_DB_US_MIN		500
#define JP_DB_US_MAX		20000
#define JP_DB_US_DEFAULT	5000

struct jp_db {
	int reported;	/* the level last reported */
	int locked;	/* inside the lockout after a reported change */
};

/* the state userspace already has (polled before, or the open's sync), no lockout */
static inline void jp_db_reset(struct jp_db *d, int level)
{
	d->reported = level ? 1 : 0;
	d->locked = 0;
}

/*
 * An edge, the pin now at level.  1: report level now and start the lockout.
 * 0: nothing (inside the lockout, or no change from what was reported).
 */
static inline int jp_db_edge(struct jp_db *d, int level)
{
	level = level ? 1 : 0;
	if (d->locked || level == d->reported)
		return 0;
	d->reported = level;
	d->locked = 1;
	return 1;
}

/*
 * The lockout ended, the pin now at level.  1: report level now and start the
 * lockout again.  0: the button is free (no change while it was locked).
 */
static inline int jp_db_lock_end(struct jp_db *d, int level)
{
	level = level ? 1 : 0;
	if (level != d->reported) {
		d->reported = level;
		d->locked = 1;
		return 1;
	}
	d->locked = 0;
	return 0;
}

/* the sysfs value, in microseconds, held to what the driver accepts */
static inline unsigned int jp_db_clamp_us(long us)
{
	if (us < JP_DB_US_MIN)
		return JP_DB_US_MIN;
	if (us > JP_DB_US_MAX)
		return JP_DB_US_MAX;
	return (unsigned int)us;
}

#endif /* ROCKNIX_JOYPAD_DEBOUNCE_H */
