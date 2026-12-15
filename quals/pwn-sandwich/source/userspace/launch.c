/*
 * launch.c - restricted-shell launcher. Drops to an unprivileged uid with seccomp allowlist
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <grp.h>
#include <errno.h>
#include <sys/prctl.h>
#include <linux/audit.h>
#include <linux/filter.h>
#include <linux/seccomp.h>
#include <sys/syscall.h>
#include <stddef.h>

#define UID 1000

static const int allowed[] = {
	__NR_read, __NR_write, __NR_open, __NR_openat, __NR_close, __NR_lseek,
	__NR_readv, __NR_writev, __NR_pread64, __NR_pwrite64,
	__NR_dup, __NR_dup2, __NR_dup3, __NR_pipe, __NR_pipe2, __NR_fcntl,
	__NR_stat, __NR_fstat, __NR_lstat, __NR_newfstatat, __NR_getdents64,
	__NR_poll, __NR_ppoll, __NR_select, __NR_pselect6,
	__NR_access, __NR_faccessat, __NR_unlink, __NR_unlinkat,
	__NR_chmod, __NR_fchmod, __NR_fchmodat, __NR_readlink, __NR_readlinkat,
	__NR_getcwd, __NR_chdir, __NR_fchdir, __NR_mkdir, __NR_rmdir,
	__NR_rename, __NR_umask, __NR_truncate, __NR_ftruncate,
	__NR_ioctl,
	__NR_mmap, __NR_munmap, __NR_mprotect, __NR_mremap, __NR_madvise, __NR_brk,
	__NR_clone, __NR_fork, __NR_vfork, __NR_execve, __NR_wait4,
	__NR_setpgid, __NR_getpgid, __NR_getpgrp, __NR_setsid, __NR_getsid,
	__NR_msgget, __NR_msgsnd, __NR_msgrcv, __NR_msgctl,
	__NR_add_key, __NR_keyctl,
	__NR_rt_sigaction, __NR_rt_sigprocmask, __NR_rt_sigreturn,
	__NR_rt_sigpending, __NR_sigaltstack, __NR_kill, __NR_tgkill,
	__NR_getpid, __NR_getppid, __NR_gettid, __NR_getuid, __NR_geteuid,
	__NR_getgid, __NR_getegid, __NR_getgroups, __NR_getrlimit, __NR_prlimit64,
	__NR_getrusage, __NR_sysinfo, __NR_uname, __NR_prctl,
	__NR_setuid, __NR_setgid, __NR_setgroups, __NR_setresuid, __NR_setresgid,
	__NR_setreuid, __NR_setregid, __NR_getresuid, __NR_getresgid,
	__NR_nanosleep, __NR_clock_nanosleep, __NR_clock_gettime,
	__NR_gettimeofday, __NR_futex, __NR_sched_yield, __NR_getrandom,
	__NR_arch_prctl, __NR_set_tid_address, __NR_set_robust_list,
	__NR_exit, __NR_exit_group,
#ifdef __NR_faccessat2
	__NR_faccessat2,
#endif
#ifdef __NR_renameat2
	__NR_renameat2,
#endif
#ifdef __NR_statx
	__NR_statx,
#endif
#ifdef __NR_clone3
	__NR_clone3,
#endif
#ifdef __NR_rseq
	__NR_rseq,
#endif
};

static void install_seccomp(void)
{
	size_t n = sizeof(allowed) / sizeof(allowed[0]);
	size_t base = 4;
	size_t len = base + n + 2, i;
	struct sock_filter *f = calloc(len, sizeof(*f));
	struct sock_filter head[] = {
		BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, arch)),
		BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, AUDIT_ARCH_X86_64, 1, 0),
		BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_KILL_PROCESS),
		BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, nr)),
	};
	struct sock_fprog prog = { .len = len, .filter = f };
	size_t kill_at = base + n;        
	size_t allow_at = base + n + 1;   

	if (!f) { perror("calloc"); exit(1); }
	for (i = 0; i < 4; i++)
		f[i] = head[i];

	for (i = 0; i < n; i++) {
		struct sock_filter c =
			BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, allowed[i],
				 (__u8)(allow_at - (base + i + 1)), 0);
		f[base + i] = c;
	}

	f[kill_at]  = (struct sock_filter)BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_KILL_PROCESS);
	f[allow_at] = (struct sock_filter)BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW);

	if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) ||
	    syscall(__NR_seccomp, SECCOMP_SET_MODE_FILTER, 0, &prog)) {
		perror("seccomp");
		exit(1);
	}
}

int main(int argc, char **argv)
{
	if (argc < 2) { dprintf(2, "usage: launch <prog> [args]\n"); return 1; }
	setgroups(0, NULL);
	if (setgid(UID) || setuid(UID)) { perror("drop privs"); return 1; }
	install_seccomp();
	execv(argv[1], &argv[1]);
	perror("execv");
	return 1;
}
