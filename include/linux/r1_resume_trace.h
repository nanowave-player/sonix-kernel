/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _LINUX_R1_RESUME_TRACE_H
#define _LINUX_R1_RESUME_TRACE_H

#include <linux/kconfig.h>
#include <linux/types.h>
#include <linux/compiler_attributes.h>

/* Release-only breadcrumbs, independent of the detailed trace hooks. */
#if defined(CONFIG_DT_HIBY_R1) && defined(CONFIG_PSTORE_CONSOLE) && \
	IS_BUILTIN(CONFIG_PSTORE_RAM) && !defined(CONFIG_SONIX_RESUME_DEBUG)
#define R1_MIN_TRACE
void r1_min(const char *fmt, ...) __printf(1, 2);
#else
#define r1_min(...) do { } while (0)
#endif

enum r1_trace_group {
	R1_PANEL = 8, R1_DPU, R1_PWM, R1_LED, R1_OST, R1_SLEEP, R1_TOUCH, R1_SD, R1_GROUPS
};

#if defined(CONFIG_DT_HIBY_R1) && defined(CONFIG_SUSPEND)
void r1_resume_start(void);
unsigned long r1_defer_left(enum r1_trace_group group);
#else
#define r1_resume_start() do { } while (0)
#define r1_defer_left(group) 0UL
#endif

#if !defined(MODULE) && defined(CONFIG_SONIX_RESUME_DEBUG)
void r1_clock_trace(const char *stage);
void r1_pm_trace(const char *fmt, ...) __printf(1, 2);
bool r1_defer_enabled(enum r1_trace_group group);
void r1_trace_start(void);
void r1_trace_wake(void);
void r1_trace_thaw(void);
void r1_trace_display(void);
void r1_trace_display_end(void);
unsigned int r1_display_mode(void);
void r1_ost_trace(unsigned int phase, unsigned long ticks);
void r1_sleep_trace(const char *phase, int pid, unsigned long expires);
void r1_trace_idle(bool enter);
/* Preserve the original ignored return value and evaluate exactly once. */
#define r1_display_call(group, label, call) do { \
	int r1_rc; \
	r1_event(group, "+ " label); \
	r1_rc = (call); \
	r1_event(group, "- " label " rc=%d", r1_rc); \
} while (0)
extern unsigned int r1_boot_rsr;
bool r1_trace_detail(void);
void r1_event(unsigned int group, const char *fmt, ...) __printf(2, 3);
#else
#define r1_trace_display() do { } while (0)
#define r1_trace_display_end() do { } while (0)
#define r1_display_mode() 0U
#define r1_ost_trace(...) do { } while (0)
#define r1_sleep_trace(...) do { } while (0)
#define r1_trace_idle(...) do { } while (0)
#define r1_display_call(group, label, call) do { call; } while (0)
#define r1_defer_enabled(group) true
#define r1_trace_start() do { } while (0)
#define r1_trace_wake() do { } while (0)
#define r1_trace_thaw() do { } while (0)
#define r1_trace_detail() false
#define r1_event(...) do { } while (0)
#define r1_clock_trace(...) do { } while (0)
#define r1_pm_trace(...) do { } while (0)
#endif
#endif
