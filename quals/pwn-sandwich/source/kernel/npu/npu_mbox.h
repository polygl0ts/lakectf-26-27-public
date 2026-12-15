/*
 * more plumbing for transport to coprocessor.
*
 */

#ifndef NPU_MBOX_H
#define NPU_MBOX_H

#include <linux/io.h>
#include <linux/mutex.h>
#include <linux/completion.h>

#include "mbox.h"

struct npu_mbox {
	void __iomem *region;
	u32 rx_head;                    
	struct completion reply_ready;
	struct mbox_msg reply;
};

#define NPU_O_MAGIC    (MBOX_CTRL_OFF + offsetof(struct mbox_ctrl, magic))
#define NPU_O_ABI      (MBOX_CTRL_OFF + offsetof(struct mbox_ctrl, abi_version))
#define NPU_O_FWREADY  (MBOX_CTRL_OFF + offsetof(struct mbox_ctrl, fw_ready))
#define NPU_O_H2C_HEAD (MBOX_CTRL_OFF + offsetof(struct mbox_ctrl, h2c) + offsetof(struct mbox_ring, head))
#define NPU_O_H2C_TAIL (MBOX_CTRL_OFF + offsetof(struct mbox_ctrl, h2c) + offsetof(struct mbox_ring, tail))
#define NPU_O_C2H_HEAD (MBOX_CTRL_OFF + offsetof(struct mbox_ctrl, c2h) + offsetof(struct mbox_ring, head))
#define NPU_O_C2H_TAIL (MBOX_CTRL_OFF + offsetof(struct mbox_ctrl, c2h) + offsetof(struct mbox_ring, tail))
#define NPU_O_MODELLEN (MBOX_CTRL_OFF + offsetof(struct mbox_ctrl, model_len))

static inline u32 npu__rd32(struct npu_mbox *mb, u32 off)
{
	return readl(mb->region + off);
}

static inline void npu__wr32(struct npu_mbox *mb, u32 off, u32 v)
{
	writel(v, mb->region + off);
}

static inline void npu__slot(struct npu_mbox *mb, u32 base, u32 idx,
			     void *msg, bool to_dev)
{
	void __iomem *p = mb->region + base +
		(idx & (MBOX_RING_SLOTS - 1)) * sizeof(struct mbox_msg);
	if (to_dev)
		memcpy_toio(p, msg, sizeof(struct mbox_msg));
	else
		memcpy_fromio(msg, p, sizeof(struct mbox_msg));
}

static inline void npu_mbox_init(struct npu_mbox *mb, void __iomem *region)
{
	mb->region = region;
	mb->rx_head = 0;
	init_completion(&mb->reply_ready);

	npu__wr32(mb, NPU_O_H2C_HEAD, 0);
	npu__wr32(mb, NPU_O_H2C_TAIL, 0);
	npu__wr32(mb, NPU_O_C2H_HEAD, 0);
	npu__wr32(mb, NPU_O_C2H_TAIL, 0);
	npu__wr32(mb, NPU_O_MODELLEN, 0);
	npu__wr32(mb, NPU_O_FWREADY, 0);
	npu__wr32(mb, NPU_O_ABI, MBOX_ABI_VERSION);
	writeq(MBOX_MAGIC, mb->region + NPU_O_MAGIC);
}

static inline void npu_mbox_set_model_len(struct npu_mbox *mb, u32 len)
{
	npu__wr32(mb, NPU_O_MODELLEN, len);
}

static inline bool npu_mbox_send(struct npu_mbox *mb, const struct mbox_msg *m)
{
	u32 t = npu__rd32(mb, NPU_O_H2C_TAIL);
	u32 h = npu__rd32(mb, NPU_O_H2C_HEAD);

	if ((u32)(t - h) >= MBOX_RING_SLOTS)
		return false;

	npu__slot(mb, MBOX_H2C_OFF, t, (void *)m, true);
	wmb();
	npu__wr32(mb, NPU_O_H2C_TAIL, t + 1);
	return true;
}

static inline int npu_mbox_request(struct npu_mbox *mb, struct mutex *xfer,
				   struct mutex *ring, const struct mbox_msg *m,
				   struct mbox_msg *reply)
{
	bool queued;
	long r;

	mutex_lock(xfer);
	reinit_completion(&mb->reply_ready);

	mutex_lock(ring);
	queued = npu_mbox_send(mb, m);
	mutex_unlock(ring);

	if (!queued) {
		mutex_unlock(xfer);
		return -EBUSY;
	}

	r = wait_for_completion_timeout(&mb->reply_ready, 2 * HZ);
	if (r)
		*reply = mb->reply;
	mutex_unlock(xfer);
	return r ? 0 : -ETIMEDOUT;
}

static inline bool npu_mbox_write_model(struct npu_mbox *mb, u32 off,
				       const void *src, u32 len)
{
	if (off > MBOX_DATA_SIZE || len > MBOX_DATA_SIZE - off)
		return false;
	memcpy_toio(mb->region + MBOX_DATA_OFF + off, src, len);
	return true;
}

static inline bool npu_mbox_read_output(struct npu_mbox *mb, u32 frame, void *dst)
{
	if (frame >= MBOX_OUT_FRAMES)
		return false;
	memcpy_fromio(dst, mb->region + MBOX_OUT_OFF + frame * MBOX_OUT_FRAME_SZ,
		      MBOX_OUT_FRAME_SZ);
	return true;
}

static inline unsigned long npu_mbox_errtxt(struct npu_mbox *mb)
{
	return (unsigned long)mb->region + MBOX_ERRTXT_OFF;
}

static inline bool npu_mbox_drained(struct npu_mbox *mb)
{
	return npu__rd32(mb, NPU_O_H2C_HEAD) == npu__rd32(mb, NPU_O_H2C_TAIL);
}

static inline bool npu_mbox_poll(struct npu_mbox *mb, struct mbox_msg *m)
{
	if (mb->rx_head == npu__rd32(mb, NPU_O_C2H_TAIL))
		return false;
	npu__slot(mb, MBOX_C2H_OFF, mb->rx_head, m, false);
	rmb();
	npu__wr32(mb, NPU_O_C2H_HEAD, ++mb->rx_head);
	return true;
}

static inline void npu_mbox_deliver_reply(struct npu_mbox *mb,
					  const struct mbox_msg *m)
{
	mb->reply = *m;
	complete(&mb->reply_ready);
}

#endif /* NPU_MBOX_H */
