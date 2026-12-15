/*
 * drvtest.c - throwaway honest-path test for /dev/npu (NOT shipped).
 * Exercises the full legitimate lifecycle several times: open, info, submit,
 * stage a benign model, submit, arm frames, close. Proves M4 without the bug.
 */
#define _GNU_SOURCE
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <sys/ioctl.h>

#include "mbox.h"
#include "nim.h"
#include "npu_uapi.h"

static void stage_model(unsigned char *data)
{
	struct nim_header *h = (struct nim_header *)data;
	struct nim_node *n = (struct nim_node *)(data + sizeof(*h));
	memset(data, 0, 0x100);
	h->magic = NIM_MAGIC;
	h->version = NIM_VERSION;
	h->node_off = sizeof(*h);
	h->node_count = 1;
	n[0].slot = 0;
	n[0].value = 0;
}

static int once(int iter)
{
	struct npu_submit sub;
	struct npu_run arm;
	struct npu_result res;
	uint64_t out[NPU_OUT_FRAME_BYTES / 8];
	uint32_t tickets[NPU_MAX_ARM];
	unsigned char model[0x100];
	int fd, i, rc;

	fd = open("/dev/npu", O_RDWR);
	if (fd < 0) { perror("open"); return -1; }

	if (iter == 0)
		dprintf(1, "DRVTEST: data_size=%llu max_frames=%u\n",
			(unsigned long long)MBOX_DATA_SIZE, NPU_MAX_ARM);

	/* honest path: build the model in ordinary memory, let the driver stage
	 * it into the device's data area - no mapping of device memory */
	stage_model(model);
	memset(&sub, 0, sizeof(sub));
	sub.model_len = sizeof(struct nim_header) + sizeof(struct nim_node);
	sub.model = (uint64_t)(uintptr_t)model;
	if (ioctl(fd, NPU_SUBMIT, &sub)) { perror("SUBMIT"); close(fd); return -1; }

	if (ioctl(fd, NPU_PING, 0)) { perror("PING"); }

	/* arm one frame, collect its ticket, grab the result; honest fw => 42 */
	arm.count = 1;
	arm.tickets = (uint64_t)(uintptr_t)tickets;
	if (ioctl(fd, NPU_RUN, &arm)) { perror("ARM"); close(fd); return -1; }

	memset(&res, 0, sizeof(res));
	res.ticket = tickets[0];
	res.output = (uint64_t)(uintptr_t)out;
	for (i = 0; i < 1000; i++) {
		rc = ioctl(fd, NPU_GET_RESULT, &res);
		if (rc == 0) break;
		if (errno != EAGAIN) { perror("GET_RESULT"); close(fd); return -1; }
		usleep(1000);
	}
	if (rc != 0 || res.scalar != 42 || res.status != NPU_RES_SUCCESS) {
		dprintf(1, "DRVTEST: bad result %llu/0x%llx (want 42/success)\n",
			(unsigned long long)res.scalar, (unsigned long long)res.status);
		close(fd); return -1;
	}
	/* the frame's activation output: the driver snapshotted it out of the
	 * shared window, so word j must be result + node + j (node == 0 here) */
	{
		unsigned j;

		for (j = 0; j < NPU_OUT_FRAME_BYTES / 8; j++)
			if (out[j] != 42 + j) {
				dprintf(1, "DRVTEST: bad output word %u = %llu "
					"(want %llu)\n", j,
					(unsigned long long)out[j],
					(unsigned long long)(42 + j));
				close(fd); return -1;
			}
		if (iter == 0)
			dprintf(1, "DRVTEST: activation output ok "
				"(%u bytes, word0=%llu word61=%llu)\n",
				NPU_OUT_FRAME_BYTES,
				(unsigned long long)out[0],
				(unsigned long long)out[NPU_OUT_FRAME_BYTES / 8 - 1]);
	}

	/* error path: the model declares one node, so frame 1 has none. The
	 * firmware reports BADNODE and records why in its log object; the driver
	 * stages that text into the session and hands it back as the output. */
	{
		int fd2 = open("/dev/npu", O_RDWR);   /* one block per session */

		if (fd2 < 0) { perror("open2"); close(fd); return -1; }
		arm.count = 2;
		arm.tickets = (uint64_t)(uintptr_t)tickets;
		if (ioctl(fd2, NPU_RUN, &arm)) {
			perror("ARM2"); close(fd2); close(fd); return -1;
		}

		memset(&res, 0, sizeof(res));
		res.ticket = tickets[1];
		res.output = (uint64_t)(uintptr_t)out;
		memset(out, 0, sizeof(out));
		for (i = 0; i < 1000; i++) {
			rc = ioctl(fd2, NPU_GET_RESULT, &res);
			if (rc == 0) break;
			if (errno != EAGAIN) {
				perror("GET_RESULT2");
				close(fd2); close(fd); return -1;
			}
			usleep(1000);
		}
		if (rc != 0 || res.status != NPU_RES_BADNODE) {
			dprintf(1, "DRVTEST: frame 1 status 0x%llx (want BADNODE)\n",
				(unsigned long long)res.status);
			close(fd2); close(fd); return -1;
		}
		if (memcmp(out, "[NPU] ", 6) || ((const char *)out)[6] == 0) {
			dprintf(1, "DRVTEST: no staged error text (got \"%.24s\")\n",
				(const char *)out);
			close(fd2); close(fd); return -1;
		}
		if (iter == 0)
			dprintf(1, "DRVTEST: staged error text = \"%.60s\"\n",
				(const char *)out);
		close(fd2);
	}

	close(fd);
	return 0;
}

int main(void)
{
	int i;
	for (i = 0; i < 3; i++) {
		if (once(i)) { dprintf(1, "DRVTEST: FAIL at iter %d\n", i); return 1; }
		dprintf(1, "DRVTEST: iter %d ok\n", i);
	}
	dprintf(1, "DRVTEST: PASS\n");
	return 0;
}
