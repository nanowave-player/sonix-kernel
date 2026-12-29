/* SPDX-License-Identifier: GPL-2.0 */
#ifndef __HIBY_SOUND_SWITCH_H__
#define __HIBY_SOUND_SWITCH_H__

#include <linux/jiffies.h>

/* Use the same tick for idle jack and remote checks (200/40 ms).
 * Never postpone a poll. Active button scans and debounce use the
 * original relative delays, not the idle grid.
 */
static inline unsigned long hiby_idle_delay(unsigned long interval)
{
	if (!interval || !IS_ENABLED(CONFIG_DT_HIBY_R1))
		return interval;

	return interval - jiffies % interval;
}

// The state of a switch of hiby-sound-switch: 1 plugged, 0 not (also for a
// name it does not have), -ENODEV while it has not probed.
int hiby_sound_switch_get(const char *name);

#endif
