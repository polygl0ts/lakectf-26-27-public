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

static int cmd_ping(int fd)
{
	if (ioctl(fd, NPU_PING, 0)) {
		perror("NPU_PING");
		return 1;
	}
	puts("ping: coprocessor replied");
	return 0;
}

static int cmd_info(int fd)
{
	(void)fd;
	printf("data_size  = %llu\n", (unsigned long long)MBOX_DATA_SIZE);
	printf("max_frames = %u\n", NPU_MAX_ARM);
	printf("out_frame  = %u\n", NPU_OUT_FRAME_BYTES);
	return 0;
}

static int cmd_run(int fd)
{
	struct npu_submit sub;
	struct npu_run arm;
	struct npu_result res;
	uint64_t out[NPU_OUT_FRAME_BYTES / 8];
	struct nim_header *h;
	struct nim_node *n;
	unsigned char model[sizeof(struct nim_header) + sizeof(struct nim_node)];
	uint32_t ticket, i;
	uint64_t digest = 0;   /* firmware folds from 0 (firmware.c: sum = 0) */

	h = (struct nim_header *)model;
	n = (struct nim_node *)(model + sizeof(*h));
	memset(model, 0, sizeof(model));
	h->magic = NIM_MAGIC;
	h->version = NIM_VERSION;
	h->node_off = sizeof(*h);
	h->node_count = 1;
	n[0].slot = 1;
	n[0].value = 2;

	memset(&sub, 0, sizeof(sub));
	sub.model_len = sizeof(model);
	sub.model = (uint64_t)(uintptr_t)model;
	if (ioctl(fd, NPU_SUBMIT, &sub)) {
		perror("NPU_SUBMIT");
		return 1;
	}

	for (i = 0; i < h->node_count; i++) {
		if (n[i].slot >= FW_MAX_OBJECTS)
			continue;
		digest = nim_digest_fold(digest, n[i].value, n[i].flags);
	}
	printf("run: model digest = 0x%016llx (coprocessor) / 0x%016llx (ours)\n",
	       (unsigned long long)sub.digest, (unsigned long long)digest);
	if (sub.digest != digest) {
		fprintf(stderr, "run: DIGEST MISMATCH - the coprocessor did not "
				"load the model we staged\n");
		return 1;
	}
	puts("run: digest ok");

	arm.count = 1;
	arm.tickets = (uint64_t)(uintptr_t)&ticket;
	if (ioctl(fd, NPU_RUN, &arm)) {
		perror("NPU_RUN");
		return 1;
	}

	memset(&res, 0, sizeof(res));
	res.ticket = ticket;
	res.output = (uint64_t)(uintptr_t)out;
	while (ioctl(fd, NPU_GET_RESULT, &res)) {
		if (errno != EAGAIN) {
			perror("NPU_GET_RESULT");
			return 1;
		}
		usleep(1000);
	}

	if (res.status != NPU_RES_SUCCESS) {
		fprintf(stderr, "run: frame 0 did not complete (status=0x%llx)\n",
			(unsigned long long)res.status);
		return 1;
	}

	printf("run: frame 0 inference result = %llu\n", (unsigned long long)res.scalar);

	printf("run: frame 0 activation output = %u bytes, [0]=%llu [1]=%llu\n",
	       NPU_OUT_FRAME_BYTES, (unsigned long long)out[0],
	       (unsigned long long)out[1]);
	return 0;
}

int main(int argc, char **argv)
{
	int fd, rc;

	if (argc != 2) {
		fprintf(stderr, "usage: %s <ping|info|run>\n", argv[0]);
		return 2;
	}

	fd = open(NPU_DEV_NODE, O_RDWR);
	if (fd < 0) {
		perror("open " NPU_DEV_NODE);
		return 1;
	}

	if (!strcmp(argv[1], "ping"))
		rc = cmd_ping(fd);
	else if (!strcmp(argv[1], "info"))
		rc = cmd_info(fd);
	else if (!strcmp(argv[1], "run"))
		rc = cmd_run(fd);
	else {
		fprintf(stderr, "usage: %s <ping|info|run>\n", argv[0]);
		rc = 2;
	}

	close(fd);
	return rc;
}
