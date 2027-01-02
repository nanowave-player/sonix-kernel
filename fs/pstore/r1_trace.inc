/* SPDX-License-Identifier: GPL-2.0 */
/* Included only by the R1 debug build of ram.c. Never printk from a hook. */
unsigned int r1_boot_rsr;
module_param_named(boot_rsr, r1_boot_rsr, uint, 0444);
static unsigned int resume_level = 1;
module_param(resume_level, uint, 0644);
MODULE_PARM_DESC(resume_level, "0 off, 1 phases and stalls, 2 detailed wake events");

/* Independent, bounded isolation tests. Latch settings once per wake. */
static bool defer_touch = true, defer_sd = true;
module_param(defer_touch, bool, 0644);
module_param(defer_sd, bool, 0644);
MODULE_PARM_DESC(defer_touch, "Delay touchscreen wake for 2 s after syscore resume");
MODULE_PARM_DESC(defer_sd, "Delay microSD power-up for 2 s after syscore resume");

static bool hold_touch, hold_sd;
static unsigned long r1_until;
static bool r1_window;
static atomic_t r1_seq = ATOMIC_INIT(0);
/* status, IRQ, scheduler, idle, MMC, I2C, display/PCM, CPU */
static atomic_t r1_budget[R1_GROUPS];
static atomic_t r1_busy = ATOMIC_INIT(0);

static bool notrace r1_active(void)
{
	return READ_ONCE(resume_level) && READ_ONCE(r1_window) &&
		time_before(jiffies, READ_ONCE(r1_until));
}

bool notrace r1_trace_detail(void)
{
	return READ_ONCE(resume_level) >= 2 && r1_active();
}

bool r1_defer_enabled(enum r1_trace_group group)
{
	return group == R1_TOUCH ? READ_ONCE(hold_touch) : READ_ONCE(hold_sd);
}

static void notrace r1_record(bool event, const char *fmt, va_list ap)
{
	struct persistent_ram_zone *zone = READ_ONCE(oops_cxt.cprz);
	char buf[160];
	int len;

	/* Nested IRQs must never wait for the interrupted writer. */
	if (!zone || atomic_xchg(&r1_busy, 1))
		return;
	if (event)
		len = scnprintf(buf, sizeof(buf), "\nR1HW boot_ms=%llu ",
				div_u64(ktime_get_boot_fast_ns(), NSEC_PER_MSEC));
	else
		len = scnprintf(buf, sizeof(buf), "\nR1PM %d ",
				atomic_inc_return(&r1_seq));
	len += vscnprintf(buf + len, sizeof(buf) - len - 1, fmt, ap);
	buf[len++] = '\n';
	persistent_ram_write(zone, buf, len);
	atomic_set(&r1_busy, 0);
}

void notrace r1_pm_trace(const char *fmt, ...)
{
	va_list ap;

	if (!r1_active() || (*fmt == '+' && !r1_trace_detail()))
		return;
	va_start(ap, fmt);
	r1_record(false, fmt, ap);
	va_end(ap);
}

/* Independent limits so a burst of IRQs cannot hide the display or storage. */
void notrace r1_event(unsigned int group, const char *fmt, ...)
{
	va_list ap;

	if (group >= ARRAY_SIZE(r1_budget) || !r1_active() ||
	    (group && !r1_trace_detail()) ||
	    atomic_dec_if_positive(&r1_budget[group]) < 0)
		return;
	va_start(ap, fmt);
	r1_record(true, fmt, ap);
	va_end(ap);
}

/* The first unblank usually follows the device-resume IRQ burst. */
static bool r1_display_seen;
static unsigned int display_idle;
module_param(display_idle, uint, 0644);
MODULE_PARM_DESC(display_idle, "First level-2 unblank: 0 normal, 1 poll, 2 retain tick");
static int display_tid;
static unsigned int active_mode;
static u64 display_deadline;
static unsigned int ost_irqs, ost_done;
static unsigned long ost_ticks, ost_last_jiffy;

/* Single-core R1. A stalled display must not leave the CPU polling.
 * Use the free-running clock, independent of timer IRQ delivery. */
unsigned int notrace r1_display_mode(void)
{
	unsigned int mode = READ_ONCE(active_mode);

	if (mode && ktime_get_mono_fast_ns() >= display_deadline) {
		WRITE_ONCE(active_mode, 0);
		return 0;
	}
	return mode;
}

/* Avoid spamming pstore when short one-shots are reprogrammed. Count
 * every delivery, log the first pair per jiffy and the sleep boundaries. */
void notrace r1_ost_trace(unsigned int phase, unsigned long ticks)
{
	static bool log_pair;

	if (!READ_ONCE(display_tid) || !r1_trace_detail())
		return;
	if (!phase) {
		ost_ticks = ticks;
	} else if (phase == 1) {
		ost_irqs++;
		log_pair = ost_last_jiffy != jiffies;
		if (log_pair) {
			ost_last_jiffy = jiffies;
			r1_event(R1_OST, "+ ost irq=%u ticks=%lu j=%lu",
				 ost_irqs, ost_ticks, jiffies);
		}
	} else {
		ost_done++;
		if (log_pair)
			r1_event(R1_OST, "- ost irq=%u j=%lu", ost_done, jiffies);
	}
}

void r1_sleep_trace(const char *phase, int pid, unsigned long expires)
{
	if (pid && pid == READ_ONCE(display_tid))
		r1_event(R1_SLEEP, "sleep %s tid=%d j=%lu due=%lu ost=%u/%u ticks=%lu",
			 phase, pid, jiffies, expires, ost_irqs, ost_done, ost_ticks);
}

void r1_trace_display_end(void)
{
	if (READ_ONCE(display_tid) != current->pid)
		return;
	WRITE_ONCE(active_mode, 0);
	WRITE_ONCE(display_tid, 0);
	r1_event(R1_SLEEP, "idle-test end ost=%u/%u", ost_irqs, ost_done);
}

void r1_trace_display(void)
{
	unsigned int mode = READ_ONCE(display_idle);

	if (!r1_trace_detail() || READ_ONCE(r1_display_seen))
		return;
	WRITE_ONCE(r1_display_seen, true);
	atomic_set(&r1_budget[1], 48);
	atomic_set(&r1_budget[3], 128);
	atomic_set(&r1_budget[R1_PANEL], 64);
	atomic_set(&r1_budget[R1_DPU], 40);
	atomic_set(&r1_budget[R1_PWM], 64);
	atomic_set(&r1_budget[R1_OST], 128);
	atomic_set(&r1_budget[R1_SLEEP], 96);
	ost_irqs = 0;
	ost_done = 0;
	ost_ticks = 0;
	ost_last_jiffy = jiffies - 1;
	display_deadline = ktime_get_mono_fast_ns() + 2ULL * NSEC_PER_SEC;
	WRITE_ONCE(display_tid, current->pid);
	WRITE_ONCE(active_mode, mode <= 2 ? mode : 0);
	r1_event(R1_SLEEP, "idle-test mode=%u tid=%d limit_ms=2000",
		 READ_ONCE(active_mode), current->pid);
}

/* Outside ct_cpuidle_enter/exit. Compare the programmed deadline against
 * MONOTONIC, since BOOTTIME also includes the previous suspend interval. */
void notrace r1_trace_idle(bool enter)
{
	if (!r1_trace_detail() || atomic_read(&r1_budget[3]) <= 0)
		return;
	if (enter) {
		ktime_t next = tick_nohz_get_next_hrtimer();

		r1_event(3, "+ idle tick_off=%d next_us=%lld j=%lu",
			 tick_nohz_tick_stopped(), next == KTIME_MAX ? -1LL :
			 (long long)ktime_us_delta(next, ktime_get()), jiffies);
	} else {
		r1_event(3, "- idle resched=%d j=%lu", !!need_resched(), jiffies);
	}
}

static void r1_blocked(struct work_struct *work)
{
	struct task_struct *g, *t;

	if (!r1_active())
		return;
	r1_event(0, "blocked scan");
	rcu_read_lock();
	for_each_process_thread(g, t) {
		if (READ_ONCE(t->__state) & TASK_UNINTERRUPTIBLE)
			r1_event(0, "blocked tid=%d %.16s wchan=%ps",
				 t->pid, t->comm, (void *)get_wchan(t));
	}
	rcu_read_unlock();
}
static DECLARE_DELAYED_WORK(r1_check, r1_blocked);

void r1_trace_start(void)
{
	int i;

	WRITE_ONCE(r1_window, false);
	WRITE_ONCE(hold_touch, false);
	WRITE_ONCE(hold_sd, false);
	WRITE_ONCE(active_mode, 0);
	WRITE_ONCE(display_tid, 0);
	WRITE_ONCE(r1_display_seen, false);
	for (i = 0; i < ARRAY_SIZE(r1_budget); i++)
		atomic_set(&r1_budget[i], 0);
	cancel_delayed_work_sync(&r1_check);
	WRITE_ONCE(r1_until, jiffies + 15 * HZ);
	WRITE_ONCE(r1_window, true);
}

void r1_trace_wake(void)
{
	int i;

	WRITE_ONCE(hold_touch, READ_ONCE(defer_touch));
	WRITE_ONCE(hold_sd, READ_ONCE(defer_sd));
	if (!READ_ONCE(resume_level))
		return;
	WRITE_ONCE(r1_until, jiffies + 8 * HZ);
	for (i = 0; i < ARRAY_SIZE(r1_budget); i++)
		atomic_set(&r1_budget[i], i == 1 ? 80 : 40);
	r1_event(0, "syscore resumed");
	r1_event(0, "isolation touch=%d sd=%d delay_ms=2000", hold_touch, hold_sd);
}

/* Early device IRQs must not exhaust the userspace part of the trace. */
void r1_trace_thaw(void)
{
	int i;

	if (!r1_active())
		return;
	for (i = 1; i < ARRAY_SIZE(r1_budget); i++)
		atomic_set(&r1_budget[i], 32);
	r1_event(0, "thaw");
	schedule_delayed_work(&r1_check, 2 * HZ);
}
