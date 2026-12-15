// SPDX-License-Identifier: GPL-2.0
#include <linux/module.h>
#include <linux/sched.h>
#include <linux/stddef.h>
static int __init offprobe_init(void)
{
#define P(f) pr_err("OFF %zu = task_struct.%s\n", offsetof(struct task_struct, f), #f)
	pr_err("=== OFFPROBE3 BEGIN ===\n");
	/* fields that may sit near 1312 (before tasks=1320) and 1520 (before pid=1528) */
	P(mm); P(active_mm); P(exit_state); P(exit_code); P(exit_signal);
	P(pdeath_signal); P(flags); P(ptrace); P(stack);
	P(prio); P(static_prio); P(normal_prio); P(policy);
	P(nr_cpus_allowed); P(cpus_ptr); P(user_cpus_ptr);
	P(vfork_done); P(set_child_tid); P(clear_child_tid);
	P(tasks); P(pid); P(tgid);
	pr_err("=== OFFPROBE3 END ===\n");
	return 0;
#undef P
}
static void __exit offprobe_exit(void) {}
module_init(offprobe_init);
module_exit(offprobe_exit);
MODULE_LICENSE("GPL");
