// SPDX-License-Identifier: GPL-2.0
// Dev-only recon: confirm the fixed IDT alias and decode gate 0's handler.
#include <linux/module.h>
#include <linux/kernel.h>
static int __init recon_init(void)
{
	volatile unsigned char *idt = (void *)0xfffffe0000000000ULL;
	u16 off_low = *(u16 *)(idt + 0);
	u16 off_mid = *(u16 *)(idt + 6);
	u32 off_high = *(u32 *)(idt + 8);
	u64 handler = (u64)off_low | ((u64)off_mid << 16) | ((u64)off_high << 32);
	printk("RECON idt_fixed_gate0_handler=%llx\n", handler);
	printk("RECON idt_fixed_raw=%16ph\n", (void *)idt);
	return 0;
}
static void __exit recon_exit(void) {}
module_init(recon_init);
module_exit(recon_exit);
MODULE_LICENSE("GPL");
