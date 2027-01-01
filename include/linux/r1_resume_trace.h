/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _LINUX_R1_RESUME_TRACE_H
#define _LINUX_R1_RESUME_TRACE_H

#include <linux/kconfig.h>
#include <linux/compiler_attributes.h>

#if !defined(MODULE) && defined(CONFIG_PM) && defined(CONFIG_DT_HIBY_R1) && IS_BUILTIN(CONFIG_PSTORE_RAM) && defined(CONFIG_PSTORE_CONSOLE)
void r1_clock_trace(const char *stage);
void r1_pm_trace(const char *fmt, ...) __printf(1, 2);
#else
#define r1_clock_trace(...) do { } while (0)
#define r1_pm_trace(...) do { } while (0)
#endif
#endif
