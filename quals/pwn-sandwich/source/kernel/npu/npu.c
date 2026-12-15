#define pr_fmt(fmt) "NPU: " fmt

#include <linux/module.h>
#include <linux/pci.h>
#include <linux/miscdevice.h>
#include <linux/fs.h>
#include <linux/io.h>
#include <linux/kthread.h>
#include <linux/sched.h>
#include <linux/delay.h>
#include <linux/slab.h>
#include <linux/mm.h>
#include <linux/uaccess.h>
#include <linux/mutex.h>
#include <linux/bitmap.h>
#include <linux/kref.h>
#include <linux/build_bug.h>

#include "mbox.h"
#include "nim.h"
#include "npu_uapi.h"
#include "npu_mbox.h"

#define NPU_MAX_MSGID   4096
#define NPU_REAP_TICK_MS   5
#define NPU_REAP_CAP_MS    3000

#define NPU_STAGE_CHUNK    PAGE_SIZE
#define NPU_MAX_UID     256
#define NPU_OUTPUT_BYTES (NPU_BLOCK_BYTES - NPU_MAX_ARM * \
			  (int)sizeof(struct npu_request))

#define NPU_ERR_ZERO   256
#define NPU_ERR_TAG    "[NPU] "
#define NPU_ERR_TAGLEN (sizeof(NPU_ERR_TAG) - 1)

static_assert(NPU_ERR_TAGLEN + MBOX_ERRTXT_LEN <= NPU_ERR_ZERO,
	      "staged error message overruns the zeroed window");
static_assert(NPU_ERR_ZERO <= NPU_OUT_FRAME_BYTES,
	      "error text does not fit the result output frame");

struct npu_request {
	u64 scalar;
	u64 status;
	u64 err_src;
	u64 err_dst;
};

#define NPU_RING_SLOTS NPU_MAX_ARM
struct npu_request_block {
	struct npu_request slots[NPU_RING_SLOTS];
	u8 output[NPU_RING_SLOTS][NPU_OUT_FRAME_BYTES];
};

static_assert(sizeof(struct npu_request) == 32, "npu_request layout drift");
static_assert(sizeof(struct npu_request_block) == NPU_BLOCK_BYTES, "request block must be a page");
static_assert(NPU_MAX_ARM == MBOX_OUT_FRAMES, "arming budget vs device output slots");
static_assert(NPU_OUT_FRAME_BYTES == MBOX_OUT_FRAME_SZ, "output frame size drift");
static_assert(NPU_OUTPUT_BYTES == MBOX_OUT_BYTES, "output region size drift");

struct npu_msgid_slot {
	int claimed;
	int delivered;
	u32 uid;
	u32 gen;
	struct npu_request *req;
};

struct npu_session;

struct npu_dev {
	struct kref ref;
	struct pci_dev *pdev;
	void __iomem *region;
	phys_addr_t bar_phys;
	struct miscdevice misc;
	struct task_struct *poller;

	struct npu_mbox mbox;
	struct mutex lock;
	struct mutex xfer;
	struct mutex model;
	void *stage;

	struct npu_msgid_slot msgid[NPU_MAX_MSGID];
	struct npu_request_block *req_frames[NPU_MAX_UID];
	struct npu_session *sessions[NPU_MAX_UID];
	DECLARE_BITMAP(uid_map, NPU_MAX_UID);
	u32 msgid_next;
	u32 gen_next;
};

struct npu_session {
	struct npu_dev *dev;
	u32 uid;
	u32 gen;
	u8 err_text[NPU_ERR_ZERO];
};

static struct npu_dev *gdev;

static void npu_dev_free(struct kref *ref);

static volatile size_t npu_block_sz = sizeof(struct npu_request_block);

static int alloc_msgid(struct npu_dev *d)
{
	int i;
	for (i = 0; i < NPU_MAX_MSGID; i++) {
		u32 idx = (d->msgid_next + i) % NPU_MAX_MSGID;
		if (!d->msgid[idx].claimed) {
			d->msgid_next = (idx + 1) % NPU_MAX_MSGID;
			return idx;
		}
	}
	return -1;
}

static void issue_save_ref(struct npu_dev *d, int id, u32 uid,
			   u32 gen, struct npu_request *req)
{
	d->msgid[id].uid = uid;
	d->msgid[id].gen = gen;
	d->msgid[id].req = req;
	d->msgid[id].delivered = 0;
	d->msgid[id].claimed = 1;
}

static struct npu_request *claim_peek_ref(struct npu_dev *d, u32 id)
{
	if (id >= NPU_MAX_MSGID)
		return NULL;
	if (!d->msgid[id].claimed)
		return NULL;
	return d->msgid[id].req;
}

static void claim_release_ref(struct npu_dev *d, u32 id)
{
	if (id < NPU_MAX_MSGID)
		d->msgid[id].claimed = 0;
}

static void deliver_result(struct npu_request *req, struct mbox_msg *m)
{
	WRITE_ONCE(req->scalar, m->val0);
	WRITE_ONCE(req->status, m->val1);
}

static void npu_stage_err_msg(struct npu_request *req)
{
	const u8 *src = (const u8 *)(unsigned long)READ_ONCE(req->err_src);
	u8 *dst = (u8 *)(unsigned long)READ_ONCE(req->err_dst);

	if (!src || !dst)
		return;

	memset(dst, 0, NPU_ERR_ZERO);
	memcpy(dst, NPU_ERR_TAG, NPU_ERR_TAGLEN);
	memcpy(dst + NPU_ERR_TAGLEN, src + MBOX_ERRTXT_TEXT_OFF, MBOX_ERRTXT_LEN);
}

static int npu_service_replies(struct npu_dev *d)
{
	struct mbox_msg m;
	int n = 0;

	mutex_lock(&d->lock);
	while (npu_mbox_poll(&d->mbox, &m)) {
		if (m.type == MSG_RESULT) {
			struct npu_request *req = claim_peek_ref(d, m.msgid);

			if (req && !d->msgid[m.msgid].delivered) {
				u32 uid = d->msgid[m.msgid].uid;
				u32 gen = d->msgid[m.msgid].gen;
				struct npu_request_block *blk =
					uid < NPU_MAX_UID ? d->req_frames[uid] : NULL;
				struct npu_session *s =
					uid < NPU_MAX_UID ? d->sessions[uid] : NULL;

				deliver_result(req, &m);
				d->msgid[m.msgid].delivered = 1;

				if (m.status != 0)
					npu_stage_err_msg(req);

				if (blk && s && s->gen == gen &&
				    req >= blk->slots &&
				    req < &blk->slots[NPU_RING_SLOTS]) {
					u32 fid = req - blk->slots;

					npu_mbox_read_output(&d->mbox, fid,
							     blk->output[fid]);
				} else {
					claim_release_ref(d, m.msgid);
				}
			}
		} else {
			npu_mbox_deliver_reply(&d->mbox, &m);
		}
		n++;
	}
	mutex_unlock(&d->lock);
	return n;
}

static int npu_poller(void *arg)
{
	struct npu_dev *d = arg;

	while (!kthread_should_stop()) {
		if (!npu_service_replies(d))
			usleep_range(100, 300);
	}
	return 0;
}

static long npu_ioctl(struct file *f, unsigned int cmd, unsigned long arg)
{
	struct npu_session *s = f->private_data;
	struct npu_dev *d = s->dev;
	struct mbox_msg m, reply;

	switch (cmd) {
	case NPU_PING: {
		memset(&m, 0, sizeof(m));
		m.type = MSG_PING;
		if (npu_mbox_request(&d->mbox, &d->xfer, &d->lock, &m, &reply))
			return -ETIMEDOUT;
		return reply.type == MSG_PONG ? 0 : -EIO;
	}
	case NPU_SUBMIT: {
		struct npu_submit sub;
		u32 done = 0;
		int rc;

		if (copy_from_user(&sub, (void __user *)arg, sizeof(sub)))
			return -EFAULT;
		if (sub.model_len > MBOX_DATA_SIZE)
			return -EINVAL;
		if (sub.model_len && !sub.model)
			return -EINVAL;

		mutex_lock(&d->model);
		while (done < sub.model_len) {
			u32 n = min_t(u32, NPU_STAGE_CHUNK, sub.model_len - done);

			if (copy_from_user(d->stage, (void __user *)
					   (unsigned long)(sub.model + done), n)) {
				mutex_unlock(&d->model);
				return -EFAULT;
			}
			if (!npu_mbox_write_model(&d->mbox, done, d->stage, n)) {
				mutex_unlock(&d->model);
				return -EINVAL;
			}
			done += n;
		}

		npu_mbox_set_model_len(&d->mbox, sub.model_len);
		memset(&m, 0, sizeof(m));
		m.type = MSG_LOAD;
		m.arg0 = sub.model_len;
		rc = npu_mbox_request(&d->mbox, &d->xfer, &d->lock, &m, &reply);
		mutex_unlock(&d->model);
		if (rc)
			return rc;
		if (reply.type != MSG_LOADED || reply.status != 0)
			return -EIO;
		sub.digest = reply.val0;
		if (copy_to_user((void __user *)arg, &sub, sizeof(sub)))
			return -EFAULT;
		return 0;
	}
	case NPU_RUN: {
		struct npu_run a;
		struct npu_request_block *block;
		u32 *tickets;
		u32 i;

		if (copy_from_user(&a, (void __user *)arg, sizeof(a)))
			return -EFAULT;
		if (a.count < 1 || a.count > NPU_MAX_ARM)
			return -EINVAL;

		tickets = kmalloc_array(NPU_MAX_ARM, sizeof(*tickets), GFP_KERNEL);
		if (!tickets)
			return -ENOMEM;

		block = kzalloc(npu_block_sz, GFP_KERNEL);
		if (!block) {
			kfree(tickets);
			return -ENOMEM;
		}

		mutex_lock(&d->lock);
		if (d->req_frames[s->uid]) {
			mutex_unlock(&d->lock);
			kfree(block);
			kfree(tickets);
			return -EBUSY;
		}
		d->req_frames[s->uid] = block;

		for (i = 0; i < a.count; i++) {
			struct npu_request *req = &block->slots[i];
			int id;

			id = alloc_msgid(d);
			if (id < 0)
				break;
			tickets[i] = id;
			req->err_src = npu_mbox_errtxt(&d->mbox);
			req->err_dst = (u64)(unsigned long)s->err_text;
			issue_save_ref(d, id, s->uid, s->gen, req);

			memset(&m, 0, sizeof(m));
			m.type = MSG_PROCESS;
			m.session = s->uid;
			m.msgid = id;
			m.arg0 = i;
			m.arg1 = (u32)(unsigned long)req;
			m.arg2 = (u32)((unsigned long)req >> 32);

			if (!npu_mbox_send(&d->mbox, &m)) {
				claim_release_ref(d, id);
				break;
			}
		}
		if (!i)
			d->req_frames[s->uid] = NULL;
		mutex_unlock(&d->lock);

		if (!i) {
			kfree(block);
			kfree(tickets);
			return -EBUSY;
		}

		if (a.tickets && i &&
		    copy_to_user((void __user *)(unsigned long)a.tickets,
				 tickets, i * sizeof(u32))) {
			kfree(tickets);
			return -EFAULT;
		}
		kfree(tickets);
		return 0;
	}
	case NPU_GET_RESULT: {
		struct npu_result gr;
		struct npu_request_block *blk;
		struct npu_request *req;
		u8 out[NPU_OUT_FRAME_BYTES];
		u64 scalar, status;
		u32 fid;

		if (copy_from_user(&gr, (void __user *)arg, sizeof(gr)))
			return -EFAULT;

		mutex_lock(&d->lock);
		if (gr.ticket >= NPU_MAX_MSGID ||
		    !d->msgid[gr.ticket].claimed ||
		    d->msgid[gr.ticket].uid != s->uid ||
		    d->msgid[gr.ticket].gen != s->gen) {
			mutex_unlock(&d->lock);
			return -EINVAL;
		}

		blk = d->req_frames[s->uid];
		req = d->msgid[gr.ticket].req;
		if (!blk || req < blk->slots ||
		    req >= &blk->slots[NPU_RING_SLOTS]) {
			mutex_unlock(&d->lock);
			return -EINVAL;
		}
		fid = req - blk->slots;

		status = READ_ONCE(req->status);
		if (status == NPU_RES_NONE) {
			mutex_unlock(&d->lock);
			return -EAGAIN;
		}
		scalar = READ_ONCE(req->scalar);

		if (gr.output) {
			if (status != NPU_RES_SUCCESS) {
				memset(out, 0, sizeof(out));
				memcpy(out, s->err_text, NPU_ERR_ZERO);
			} else {
				memcpy(out, blk->output[fid], sizeof(out));
			}
		}

		claim_release_ref(d, gr.ticket);
		mutex_unlock(&d->lock);

		if (gr.output &&
		    copy_to_user((void __user *)(unsigned long)gr.output,
				 out, sizeof(out)))
			return -EFAULT;

		gr.scalar = scalar;
		gr.status = status;
		if (copy_to_user((void __user *)arg, &gr, sizeof(gr)))
			return -EFAULT;
		return 0;
	}
	}
	return -ENOTTY;
}

static int npu_mmap(struct file *f, struct vm_area_struct *vma)
{
	struct npu_session *s = f->private_data;
	struct npu_dev *d = s->dev;
	unsigned long size = vma->vm_end - vma->vm_start;
	phys_addr_t phys = d->bar_phys + MBOX_DATA_OFF;

	if (vma->vm_pgoff != 0)
		return -EINVAL;
	if (size > MBOX_DATA_SIZE)
		return -EINVAL;
	vma->vm_page_prot = pgprot_noncached(vma->vm_page_prot);
	return io_remap_pfn_range(vma, vma->vm_start, phys >> PAGE_SHIFT,
				  size, vma->vm_page_prot);
}

static int npu_open(struct inode *ino, struct file *f)
{
	struct npu_dev *d = gdev;
	struct npu_session *s;
	int uid;

	if (!d)
		return -ENODEV;

	s = kzalloc(sizeof(*s), GFP_KERNEL);
	if (!s)
		return -ENOMEM;

	mutex_lock(&d->lock);
	uid = find_first_zero_bit(d->uid_map, NPU_MAX_UID);
	if (uid < NPU_MAX_UID) {
		set_bit(uid, d->uid_map);
		s->dev = d;
		s->uid = uid;
		s->gen = ++d->gen_next;
		d->sessions[uid] = s;
	}
	mutex_unlock(&d->lock);
	if (uid >= NPU_MAX_UID) {
		kfree(s);
		return -ENOSPC;
	}

	kref_get(&d->ref);
	f->private_data = s;
	return 0;
}

static bool reap_block(struct npu_dev *d, struct npu_request_block *block)
{
	bool outstanding = false;
	int i;

	mutex_lock(&d->lock);
	for (i = 0; i < NPU_MAX_MSGID; i++) {
		struct npu_request *r = d->msgid[i].req;

		if (!d->msgid[i].claimed)
			continue;
		if (r < block->slots || r >= &block->slots[NPU_RING_SLOTS])
			continue;
		if (d->msgid[i].delivered)
			claim_release_ref(d, i);
		else
			outstanding = true;
	}
	mutex_unlock(&d->lock);
	return outstanding;
}

static int npu_release(struct inode *ino, struct file *f)
{
	struct npu_session *s = f->private_data;
	struct npu_dev *d = s->dev;
	struct npu_request_block *block;
	unsigned long deadline;

	mutex_lock(&d->lock);
	block = d->req_frames[s->uid];
	d->req_frames[s->uid] = NULL;
	d->sessions[s->uid] = NULL;
	clear_bit(s->uid, d->uid_map);
	mutex_unlock(&d->lock);

	if (block) {
		deadline = jiffies + msecs_to_jiffies(NPU_REAP_CAP_MS);
		while (reap_block(d, block)) {
			if (time_after(jiffies, deadline))
				break;
			msleep(NPU_REAP_TICK_MS);
		}
	}

	kfree(block);
	kfree(s);
	kref_put(&d->ref, npu_dev_free);
	return 0;
}

static const struct file_operations npu_fops = {
	.owner = THIS_MODULE,
	.open = npu_open,
	.release = npu_release,
	.unlocked_ioctl = npu_ioctl,
	.mmap = npu_mmap,
};

static int npu_probe(struct pci_dev *pdev, const struct pci_device_id *id)
{
	struct npu_dev *d;
	int ret;

	d = kzalloc(sizeof(*d), GFP_KERNEL);
	if (!d)
		return -ENOMEM;

	ret = pci_enable_device(pdev);
	if (ret)
		goto err_free;
	ret = pci_request_regions(pdev, "npu");
	if (ret)
		goto err_disable;

	d->pdev = pdev;
	if (pci_resource_len(pdev, 2) < MBOX_REGION_SIZE) {
		ret = -ENODEV;
		goto err_regions;
	}

	d->bar_phys = pci_resource_start(pdev, 2);
	d->region = pci_iomap(pdev, 2, MBOX_REGION_SIZE);
	if (!d->region) {
		ret = -ENOMEM;
		goto err_regions;
	}

	d->stage = (void *)__get_free_page(GFP_KERNEL);
	if (!d->stage) {
		ret = -ENOMEM;
		goto err_unmap;
	}

	pci_dev_get(pdev);
	kref_init(&d->ref);

	mutex_init(&d->lock);
	mutex_init(&d->xfer);
	mutex_init(&d->model);
	npu_mbox_init(&d->mbox, d->region);

	d->misc.minor = MISC_DYNAMIC_MINOR;
	d->misc.name = "npu";
	d->misc.fops = &npu_fops;
	d->misc.mode = 0666;
	ret = misc_register(&d->misc);
	if (ret)
		goto err_kref;

	d->poller = kthread_run(npu_poller, d, "npu-poller");

	if (!IS_ERR(d->poller))
		sched_set_fifo_low(d->poller);
	if (IS_ERR(d->poller)) {
		ret = PTR_ERR(d->poller);
		goto err_misc;
	}

	gdev = d;
	pci_set_drvdata(pdev, d);
	pr_info("bound ivshmem, /dev/npu ready (region %pa)\n", &d->bar_phys);
	return 0;

err_misc:
	misc_deregister(&d->misc);
err_kref:
	kref_put(&d->ref, npu_dev_free);
	return ret;
err_unmap:
	free_page((unsigned long)d->stage);
	pci_iounmap(pdev, d->region);
err_regions:
	pci_release_regions(pdev);
err_disable:
	pci_disable_device(pdev);
err_free:
	kfree(d);
	return ret;
}

static void npu_dev_free(struct kref *ref)
{
	struct npu_dev *d = container_of(ref, struct npu_dev, ref);
	struct pci_dev *pdev = d->pdev;

	free_page((unsigned long)d->stage);
	pci_iounmap(pdev, d->region);
	pci_release_regions(pdev);
	pci_disable_device(pdev);
	pci_dev_put(pdev);
	kfree(d);
}

static void npu_remove(struct pci_dev *pdev)
{
	struct npu_dev *d = pci_get_drvdata(pdev);

	kthread_stop(d->poller);
	misc_deregister(&d->misc);
	gdev = NULL;
	kref_put(&d->ref, npu_dev_free);
}

static const struct pci_device_id npu_ids[] = {
	{ PCI_DEVICE(IVSHMEM_VENDOR_ID, IVSHMEM_DEVICE_ID) },
	{ 0 }
};
MODULE_DEVICE_TABLE(pci, npu_ids);

static struct pci_driver npu_driver = {
	.name = "npu",
	.id_table = npu_ids,
	.probe = npu_probe,
	.remove = npu_remove,
};
module_pci_driver(npu_driver);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("NPU coprocessor driver");
