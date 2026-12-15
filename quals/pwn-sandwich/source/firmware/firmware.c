/*
 * firmware.c - the Sandwich coprocessor firmware (bare-metal aarch64).
 * Build: see build/boot-coproc.sh (freestanding, -nostdlib, start.S + fw.ld).
 */
#include <stdint.h>
#include <stddef.h>

#include "mbox.h"
#include "nim.h"

/* ===== QEMU 'virt' platform addresses ===== */
#define UART0_BASE   0x09000000UL     /* PL011 UART0                          */
#define PCIE_ECAM    0x4010000000UL   /* PCIe config space (ECAM, high)       */
#define BAR2_ADDR    FW_BAR_ADDR      /* where we program ivshmem BAR2        */

/* ===== PL011 UART (debug log only) ===== */
#define UART_DR      0x00
#define UART_FR      0x18
#define UART_LCRH    0x2c
#define UART_CR      0x30
#define UART_FR_TXFF (1u << 5)

static inline void mmio_w32(uint64_t base, uint32_t off, uint32_t v)
{
	*(volatile uint32_t *)(base + off) = v;
}
static inline uint32_t mmio_r32(uint64_t base, uint32_t off)
{
	return *(volatile uint32_t *)(base + off);
}

static void uart_init(void)
{
	mmio_w32(UART0_BASE, UART_LCRH, 0x70);   /* 8n1, FIFO enable */
	mmio_w32(UART0_BASE, UART_CR, 0x301);    /* UARTEN | TXE | RXE */
}

static void putc_(char c)
{
	while (mmio_r32(UART0_BASE, UART_FR) & UART_FR_TXFF)
		;
	mmio_w32(UART0_BASE, UART_DR, (uint8_t)c);
}

static void logln(const char *s)
{
	const char *p = "[fw] ";
	while (*p)
		putc_(*p++);
	while (*s)
		putc_(*s++);
	putc_('\n');
}

/* freestanding: the compiler may still emit these for struct copies/inits */
void *memset(void *d, int c, unsigned long n)
{
	unsigned char *p = d;
	while (n--)
		*p++ = (unsigned char)c;
	return d;
}
void *memcpy(void *d, const void *s, unsigned long n)
{
	unsigned char *p = d;
	const unsigned char *q = s;
	while (n--)
		*p++ = *q++;
	return d;
}

/*
 * MMU: a flat identity map. RAM and the PCI MMIO window (which holds the shared
 * ivshmem BAR) are Normal Non-cacheable and executable - that is the "shared
 * region is RWX" precondition. The platform MMIO registers (UART, GIC, PCIe
 * ECAM) must be Device memory; QEMU raises an external abort on a Normal-memory
 * access to them. RAM/PCI and MMIO share the first 1 GiB, so the low block is
 * split to 2 MiB granularity; everything above it is a plain 1 GiB block.
 *
 *   MAIR Attr0 = Normal-NC (executable)   -> AttrIdx 0
 *   MAIR Attr1 = Device-nGnRE             -> AttrIdx 1
 *
 * The PCI 32-bit MMIO window on QEMU 'virt' is [0x10000000, 0x3f000000); the
 * ivshmem BAR2 is programmed inside it, so that range is Normal and runs code.
 * RAM is the 1 GiB block at 0x40000000 (also Normal/executable: firmware code
 * runs there). Everything above is Device, which covers the high ECAM.
 */
#define L1_ENTRIES   512                   /* 39-bit VA, 1 GiB blocks   */
#define L2_ENTRIES   512                   /* 2 MiB blocks in block 0   */
#define PCI_MMIO_LO  0x10000000UL
#define PCI_MMIO_HI  0x3f000000UL          /* ECAM begins here          */
#define DESC_NORMAL  ((1UL << 10) | (0UL << 2) | 0x1UL)  /* AF, AttrIdx0, block */
#define DESC_DEVICE  ((1UL << 10) | (1UL << 2) | 0x1UL)  /* AF, AttrIdx1, block */

static uint64_t __attribute__((aligned(4096))) l1_table[L1_ENTRIES];
static uint64_t __attribute__((aligned(4096))) l2_block0[L2_ENTRIES];

static void mmu_init(void)
{
	uint64_t i, mair, tcr, sctlr;

	/* Low 1 GiB at 2 MiB granularity: Normal for RAM/PCI window, Device
	 * for the platform MMIO registers. */
	for (i = 0; i < L2_ENTRIES; i++) {
		uint64_t base = i << 21;
		int normal = (base >= PCI_MMIO_LO && base < PCI_MMIO_HI);
		l2_block0[i] = base | (normal ? DESC_NORMAL : DESC_DEVICE);
	}

	/* L1[0] -> the 2 MiB table; L1[1] is RAM (Normal/executable); the rest
	 * are Device, which is where the high PCIe ECAM lives. */
	l1_table[0] = (uint64_t)l2_block0 | 0x3UL;        /* table descriptor */
	l1_table[1] = (1UL << 30) | DESC_NORMAL;          /* RAM             */
	for (i = 2; i < L1_ENTRIES; i++)
		l1_table[i] = (i << 30) | DESC_DEVICE;    /* high MMIO + ECAM */

	mair = 0x04UL << 8 | 0x44UL;  /* Attr1=Device-nGnRE, Attr0=Normal-NC      */
	tcr  = (25UL)                 /* T0SZ = 25 -> 39-bit VA                   */
	     | (1UL << 23)            /* EPD1 = 1 (no TTBR1 walks)                */
	     | (0b100UL << 32);       /* IPS = 44-bit PA                          */

	asm volatile(
		"msr mair_el1, %0\n"
		"msr tcr_el1,  %1\n"
		"msr ttbr0_el1, %2\n"
		"isb\n"
		"dsb sy\n"
		"tlbi vmalle1\n"
		"dsb sy\n"
		"isb\n"
		: : "r"(mair), "r"(tcr), "r"((uint64_t)l1_table) : "memory");

	asm volatile("mrs %0, sctlr_el1" : "=r"(sctlr));
	sctlr |= 1UL;                 /* M = 1 (MMU on); caches left off (NC)     */
	asm volatile("msr sctlr_el1, %0\n isb\n" : : "r"(sctlr) : "memory");
}

/* ===== PCIe: locate ivshmem and program/enable BAR2 ===== */
#define CFG(b, d, f, r) \
	(*(volatile uint32_t *)(PCIE_ECAM + ((uint64_t)(b) << 20) + \
	 ((uint64_t)(d) << 15) + ((uint64_t)(f) << 12) + (r)))

static int pci_setup(void)
{
	unsigned d;
	for (d = 0; d < 32; d++) {
		uint32_t id = CFG(0, d, 0, 0x00);
		if (id != (IVSHMEM_VENDOR_ID | (IVSHMEM_DEVICE_ID << 16)))
			continue;
		CFG(0, d, 0, 0x18) = (uint32_t)BAR2_ADDR;  /* BAR2 low  */
		CFG(0, d, 0, 0x1c) = 0;                     /* BAR2 high */
		CFG(0, d, 0, 0x04) |= 0x2;                  /* Memory Space Enable */
		return 0;
	}
	return -1;
}

/* Per-message handler context (firmware-internal; handlers take a fw_ctx *). */
struct fw_ctx {
	uint64_t region;
	uint64_t ctrl;
	uint64_t msg;
};

/* ===== object array + dispatch table (adjacent by construction, see nim.h) == */
struct fw_state {
	uint64_t objects[FW_MAX_OBJECTS];
	uint64_t cmd_table[FW_NUM_CMDS];
};
static struct fw_state S;
static uint32_t g_nodes;        /* nodes the current model declared */

static volatile unsigned char *g_region;       /* == (void *)BAR2_ADDR */
static volatile struct mbox_ctrl *g_ctrl;
static volatile struct mbox_msg *g_h2c;
static volatile struct mbox_msg *g_c2h;

typedef void (*cmd_fn)(struct fw_ctx *);

static void barrier(void) { __sync_synchronize(); }

/*
 * Push one reply to the host. The completion ring is finite, so when it is full
 * the pipeline stalls until the host has drained a slot - a reply that has been
 * computed is never thrown away. (Overwriting would silently destroy a frame's
 * result, which the host cannot distinguish from a device that never answered.)
 * The host always drains: its poller runs at realtime priority and its teardown
 * path services the ring itself, so this cannot wedge.
 */
static void c2h_push(const struct mbox_msg *m)
{
	uint32_t tail = g_ctrl->c2h.tail;

	while ((uint32_t)(tail - g_ctrl->c2h.head) >= MBOX_RING_SLOTS)
		barrier();

	g_c2h[tail & (MBOX_RING_SLOTS - 1)] = *m;
	barrier();
	g_ctrl->c2h.tail = tail + 1;
}

static void reply(struct fw_ctx *ctx, uint32_t type, uint32_t status,
		  uint64_t val0, uint64_t val1)
{
	const struct mbox_msg *in = (const struct mbox_msg *)ctx->msg;
	struct mbox_msg out;
	memset(&out, 0, sizeof(out));
	out.type = type;
	out.msgid = in->msgid;
	out.session = in->session;
	out.status = status;
	out.val0 = val0;
	out.val1 = val1;
	c2h_push(&out);
}

static void h_ping(struct fw_ctx *ctx) { reply(ctx, MSG_PONG, 0, 0, 0); }

/*
 * Record why a frame failed, in the log object the host reads out of the shared
 * window. The host copies text[] into the session's error buffer when a frame
 * comes back with a nonzero status, so this is what the app ends up seeing.
 */
static void errtxt_set(const char *s, uint32_t val)
{
	volatile unsigned char *t =
		g_region + MBOX_ERRTXT_OFF + MBOX_ERRTXT_TEXT_OFF;
	char num[12];
	uint32_t i = 0, j = 0, k;

	while (s[i] && i < MBOX_ERRTXT_LEN - sizeof(num))
		t[i] = (unsigned char)s[i], i++;
	do {
		num[j++] = (char)('0' + val % 10);
		val /= 10;
	} while (val);
	for (k = j; k > 0; k--)
		t[i++] = (unsigned char)num[k - 1];
	while (i < MBOX_ERRTXT_LEN)
		t[i++] = 0;
}

/*
 * The "inference" over one model node. A real NPU would run the network here;
 * this stub always produces 42. The volatile sink forces the model-node read to
 * actually happen, and the UART log is a side effect the compiler cannot
 * optimise away - so the call (and the read feeding it) is always emitted.
 */
static volatile uint64_t infer_sink;

static uint64_t infer(uint64_t node)
{
	infer_sink = node;
	logln("inference step");
	return 42;            /* the result word; completion is the status */
}

/*
 * Write this frame's activation output into the shared output area. A real NPU
 * would DMA the output tensor out here; the stub emits a vector derived from
 * the result and the model node it ran, so the host can check it arrived.
 */
static void write_output(uint32_t frame, uint64_t result, uint64_t node)
{
	volatile uint64_t *o = (volatile uint64_t *)
		(g_region + MBOX_OUT_OFF + frame * MBOX_OUT_FRAME_SZ);
	uint32_t j;

	for (j = 0; j < MBOX_OUT_FRAME_SZ / 8; j++)
		o[j] = result + node + j;
}

static void h_process(struct fw_ctx *ctx)
{
	/*
	 * Honest inference: look up the model node this frame selects, run it
	 * through infer(), and return the scalar result. The lookup is bounds-
	 * checked once, off a value that lives in our own message copy - nothing
	 * racy here, unlike the model-load write in parse_model() (Bug 1).
	 * The reply is the one the protocol has: a single result word in val0,
	 * and answering immediately is what the driver's msgid slot waits for.
	 */
	const struct mbox_msg *in = (const struct mbox_msg *)ctx->msg;
	uint32_t slot = in->arg0;        /* frame id selects a model node */

	/* checked read - reject out-of-range nodes (Bug 1 is the re-fetched WRITE
	 * index in parse_model, not this path) */
	if (slot >= FW_MAX_OBJECTS || slot >= g_nodes) {
		errtxt_set("model declares no node for frame ", slot);
		reply(ctx, MSG_RESULT, 1, 0, NPU_RES_BADNODE);   /* invalid model node */
		return;
	}

	{
		uint64_t node = S.objects[slot];
		uint64_t result = infer(node);

		/* frame id doubles as the output slot; the host only ever queues
		 * frames 0..MBOX_OUT_FRAMES-1 */
		if (slot < MBOX_OUT_FRAMES)
			write_output(slot, result, node);
		reply(ctx, MSG_RESULT, 0, result, NPU_RES_SUCCESS);
	}
}

static void h_unload(struct fw_ctx *ctx)
{
	g_nodes = 0;
	g_ctrl->model_len = 0;
	reply(ctx, MSG_LOADED, 0, 0, 0);
}

/*
 * A node record lives in the shared window - memory the host keeps owning while
 * we parse - so every access to one goes through a volatile pointer and is a
 * fresh load from the window.
 */
static inline uint32_t node_slot(volatile struct nim_node *n)
{
	return n->slot;
}

/*
 * Fold one node into the running model digest (nim_digest_fold(), published in
 * nim.h). The digest goes back in the LOADED reply, where the driver hands it to
 * the client to check against its own; a production loader would also check it
 * against the model's signature before letting the model run. It is a per-node
 * cost, so a large node vector takes real time to load.
 */
static uint64_t digest_fold(volatile struct nim_node *n, uint64_t d)
{
	return nim_digest_fold(d, n->value, n->flags);
}

static void parse_model(struct fw_ctx *ctx)
{
	volatile unsigned char *data = g_region + MBOX_DATA_OFF;
	volatile struct nim_header *hdr = (volatile struct nim_header *)data;
	volatile struct nim_node *nodes;
	uint32_t i, off, count, dropped = 0;
	uint64_t sum = 0;

	if (hdr->magic != NIM_MAGIC || hdr->version != NIM_VERSION) {
		reply(ctx, MSG_LOADED, 1, 0, 0);
		return;
	}

	/* the node vector has to lie inside the shared data window */
	off = hdr->node_off;
	count = hdr->node_count;
	if (off > MBOX_DATA_SIZE ||
	    count > (MBOX_DATA_SIZE - off) / sizeof(struct nim_node)) {
		reply(ctx, MSG_LOADED, 2, 0, 0);
		return;
	}
	nodes = (volatile struct nim_node *)(data + off);

	for (i = 0; i < count; i++) {
		volatile struct nim_node *n = &nodes[i];

		/* 1. validate the destination slot */
		if (node_slot(n) >= FW_MAX_OBJECTS) {
			dropped++;              /* unsupported node - skip it */
			continue;
		}

		/* 2. fold the record into the model digest */
		sum = digest_fold(n, sum);

		/*
		 * 3. store the value.
		 *
		 * Bug 1: the slot is *re-read* here rather than carried over
		 * from the check in step 1 - and it is re-read from the shared
		 * window, which the host can write at any time. The index that
		 * was validated is therefore not necessarily the index that gets
		 * written: a slot that flips out of range between the two loads
		 * lands past objects[] in cmd_table[] (layout in nim.h), which
		 * overwrites a command handler with the node's value. Point it
		 * at bytes in the (RWX) window and the next message of that type
		 * runs host-supplied code - but only if the host wins the race
		 * between the two loads.
		 */
		S.objects[node_slot(n)] = n->value;
	}

	g_nodes = count;
	if (dropped)
		logln("model: unsupported nodes dropped");
	reply(ctx, MSG_LOADED, 0, sum, dropped);
}

static void dispatch(struct mbox_msg *m)
{
	struct fw_ctx ctx = {
		.region = BAR2_ADDR,
		.ctrl = BAR2_ADDR + MBOX_CTRL_OFF,
		.msg = (uint64_t)m,
	};
	if (m->type < FW_NUM_CMDS && S.cmd_table[m->type])
		((cmd_fn)S.cmd_table[m->type])(&ctx);
}

void cmain(void)
{
	uint32_t head;
	struct mbox_msg m;

	uart_init();
	logln("boot");

	mmu_init();

	if (pci_setup()) {
		logln("fatal: ivshmem device not found");
		for (;;)
			asm volatile("wfi");
	}

	g_region = (volatile unsigned char *)BAR2_ADDR;
	g_ctrl = (volatile struct mbox_ctrl *)(g_region + MBOX_CTRL_OFF);
	g_h2c  = (volatile struct mbox_msg *)(g_region + MBOX_H2C_OFF);
	g_c2h  = (volatile struct mbox_msg *)(g_region + MBOX_C2H_OFF);

	S.cmd_table[MSG_PING]    = (uint64_t)h_ping;
	S.cmd_table[MSG_LOAD]    = (uint64_t)parse_model;
	S.cmd_table[MSG_PROCESS] = (uint64_t)h_process;
	S.cmd_table[MSG_UNLOAD]  = (uint64_t)h_unload;

	logln("waiting for host control block");
	while (g_ctrl->magic != MBOX_MAGIC)
		barrier();
	g_ctrl->fw_ready = 1;
	logln("online");

	head = g_ctrl->h2c.head;
	for (;;) {
		barrier();
		if (head == g_ctrl->h2c.tail)
			continue;
		m = g_h2c[head & (MBOX_RING_SLOTS - 1)];
		barrier();
		g_ctrl->h2c.head = ++head;
		dispatch(&m);
	}
}
