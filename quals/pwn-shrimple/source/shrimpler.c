#include <linux/fs.h>
#include <linux/init.h>
#include <linux/module.h>
#include <linux/proc_fs.h>
#include <linux/uaccess.h>

MODULE_AUTHOR("k4lizen");
MODULE_DESCRIPTION("🦐");
MODULE_LICENSE("GPL");

#define PROC_NAME "shrimpler"

int shrimped = 0;

static ssize_t shrimpler_write(struct file* file, const char __user* data,
                               size_t size, loff_t* ppos)
{
  char buffer[0x20];
  if (_copy_from_user(buffer, data, 0x30)) {
    return -EFAULT;
  }
  return 0;
}

static const struct proc_ops fops = {
    .proc_write = shrimpler_write,
};

static struct proc_dir_entry* proc_entry;

static int __init shrimpler_init(void) {
  proc_entry = proc_create(PROC_NAME, 0666, NULL, &fops);
  return 0;
}

static void __exit shrimpler_exit(void) {
  remove_proc_entry(PROC_NAME, NULL);
}

module_init(shrimpler_init);
module_exit(shrimpler_exit);
