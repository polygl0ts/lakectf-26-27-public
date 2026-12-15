/*
 * hoststub.c - throwaway x86 userspace test harness (NOT shipped).
 *
 * Runs as init in a bring-up x86 VM. It mmaps the ivshmem BAR, initialises the
 * control block the way the kernel driver eventually will, then exercises the
 * firmware over the mailbox: PING, a benign model LOAD, and one PROCESS. Used
 * to validate ivshmem sharing + the protocol + honest firmware behaviour
 * before the real kernel driver exists.
 */
#define _GNU_SOURCE
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <dirent.h>
#include <sys/mman.h>
#include <sys/mount.h>

#include "mbox.h"
#include "nim.h"

static volatile unsigned char *R;
static volatile struct mbox_ctrl *C;
static volatile struct mbox_msg *H2C, *C2H;
static uint32_t c2h_head;

static void bar(void) { __sync_synchronize(); }

static void h2c_push(const struct mbox_msg *m)
{
	uint32_t t = C->h2c.tail;
	H2C[t & (MBOX_RING_SLOTS - 1)] = *m;
	bar();
	C->h2c.tail = t + 1;
}

/* Spin until a message arrives on the coproc->host ring. */
static void c2h_pop(struct mbox_msg *out)
{
	for (;;) {
		bar();
		if (c2h_head != C->c2h.tail) {
			*out = C2H[c2h_head & (MBOX_RING_SLOTS - 1)];
			bar();
			c2h_head++;
			return;
		}
	}
}

static int map_bar(void)
{
	const char *base = "/sys/bus/pci/devices";
	DIR *d = opendir(base);
	struct dirent *e;
	char path[512];
	int fd = -1;

	if (!d) return -1;
	while ((e = readdir(d))) {
		unsigned ven = 0, dev = 0;
		FILE *f;
		if (e->d_name[0] == '.') continue;
		snprintf(path, sizeof(path), "%s/%s/vendor", base, e->d_name);
		if ((f = fopen(path, "r"))) { if (fscanf(f, "%x", &ven) != 1) ven = 0; fclose(f); }
		snprintf(path, sizeof(path), "%s/%s/device", base, e->d_name);
		if ((f = fopen(path, "r"))) { if (fscanf(f, "%x", &dev) != 1) dev = 0; fclose(f); }
		if (ven != IVSHMEM_VENDOR_ID || dev != IVSHMEM_DEVICE_ID) continue;
		snprintf(path, sizeof(path), "%s/%s/resource2", base, e->d_name);
		fd = open(path, O_RDWR);
		break;
	}
	closedir(d);
	if (fd < 0) return -1;
	void *p = mmap(NULL, MBOX_REGION_SIZE, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	close(fd);
	if (p == MAP_FAILED) return -1;
	R = p;
	C = (void *)(R + MBOX_CTRL_OFF);
	H2C = (void *)(R + MBOX_H2C_OFF);
	C2H = (void *)(R + MBOX_C2H_OFF);
	return 0;
}

int main(void)
{
	struct mbox_msg m;

	mount("proc", "/proc", "proc", 0, NULL);
	mount("sysfs", "/sys", "sysfs", 0, NULL);

	if (map_bar()) { dprintf(1, "STUB: no ivshmem BAR\n"); for (;;) pause(); }

	/* Initialise the control block (host owns init). */
	C->h2c.head = C->h2c.tail = 0;
	C->c2h.head = C->c2h.tail = 0;
	C->model_len = 0;
	C->abi_version = MBOX_ABI_VERSION;
	bar();
	C->magic = MBOX_MAGIC;
	c2h_head = 0;

	dprintf(1, "STUB: waiting for fw_ready\n");
	while (!C->fw_ready) bar();
	dprintf(1, "STUB: fw online\n");

	/* PING */
	memset(&m, 0, sizeof(m)); m.type = MSG_PING; m.msgid = 1;
	h2c_push(&m);
	c2h_pop(&m);
	dprintf(1, "STUB: ping -> type=%u status=%u %s\n", m.type, m.status,
		m.type == MSG_PONG ? "PONG-OK" : "BAD");

	/* benign model: one node, slot 0 */
	{
		unsigned char *data = (unsigned char *)R + MBOX_DATA_OFF;
		struct nim_header *h = (struct nim_header *)data;
		struct nim_node *n = (struct nim_node *)(data + sizeof(*h));
		memset(data, 0, 0x100);
		h->magic = NIM_MAGIC; h->version = NIM_VERSION;
		h->node_off = sizeof(*h); h->node_count = 1;
		n[0].slot = 0; n[0].value = 0xdeadbeef;
		bar();
		C->model_len = sizeof(*h) + sizeof(*n);
	}
	memset(&m, 0, sizeof(m)); m.type = MSG_LOAD; m.arg0 = C->model_len;
	h2c_push(&m);
	c2h_pop(&m);
	dprintf(1, "STUB: load -> type=%u status=%u %s\n", m.type, m.status,
		(m.type == MSG_LOADED && m.status == 0) ? "LOADED-OK" : "BAD");

	/* PROCESS one frame */
	memset(&m, 0, sizeof(m)); m.type = MSG_PROCESS; m.session = 1; m.msgid = 5; m.arg0 = 41;
	h2c_push(&m);
	c2h_pop(&m);
	dprintf(1, "STUB: process -> type=%u status=%u val0=%llu %s\n", m.type, m.status,
		(unsigned long long)m.val0,
		(m.type == MSG_RESULT && m.val0 == 42) ? "RESULT-OK" : "BAD");

	dprintf(1, "STUB: DONE all-ok\n");
	for (;;) pause();
}
