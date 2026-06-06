#include <linux/module.h>
#define INCLUDE_VERMAGIC
#include <linux/build-salt.h>
#include <linux/elfnote-lto.h>
#include <linux/export-internal.h>
#include <linux/vermagic.h>
#include <linux/compiler.h>

#ifdef CONFIG_UNWINDER_ORC
#include <asm/orc_header.h>
ORC_HEADER;
#endif

BUILD_SALT;
BUILD_LTO_INFO;

MODULE_INFO(vermagic, VERMAGIC_STRING);
MODULE_INFO(name, KBUILD_MODNAME);

__visible struct module __this_module
__section(".gnu.linkonce.this_module") = {
	.name = KBUILD_MODNAME,
	.init = init_module,
#ifdef CONFIG_MODULE_UNLOAD
	.exit = cleanup_module,
#endif
	.arch = MODULE_ARCH_INIT,
};

#ifdef CONFIG_RETPOLINE
MODULE_INFO(retpoline, "Y");
#endif



static const struct modversion_info ____versions[]
__used __section("__versions") = {
	{ 0xceb66bec, "sched_clock_cpu" },
	{ 0x88db9f48, "__check_object_size" },
	{ 0x8f717bd8, "param_ops_uint" },
	{ 0x13c49cc2, "_copy_from_user" },
	{ 0x77bc13a0, "strim" },
	{ 0x8e7bdec2, "proc_create" },
	{ 0x656e4a6e, "snprintf" },
	{ 0xb742fd7, "simple_strtol" },
	{ 0x48d88a2c, "__SCT__preempt_schedule" },
	{ 0x9e61bb05, "set_freezable" },
	{ 0x69acdf38, "memcpy" },
	{ 0x37a0cba, "kfree" },
	{ 0x54496b4, "schedule_timeout_interruptible" },
	{ 0xb1fc2291, "dma_release_channel" },
	{ 0x2d57e435, "pcpu_hot" },
	{ 0x2bcd0276, "seq_lseek" },
	{ 0xb3f7646e, "kthread_should_stop" },
	{ 0x4d924f20, "memremap" },
	{ 0xb19a5453, "__per_cpu_offset" },
	{ 0xba8fbd64, "_raw_spin_lock" },
	{ 0xd64d78b4, "param_get_ulong" },
	{ 0xcbd4898c, "fortify_panic" },
	{ 0xcb6cb92a, "__dma_request_channel" },
	{ 0xbdfb6dbb, "__fentry__" },
	{ 0x8ef6d02c, "wake_up_process" },
	{ 0x65487097, "__x86_indirect_thunk_rax" },
	{ 0x122c3a7e, "_printk" },
	{ 0xf0fdf6cb, "__stack_chk_fail" },
	{ 0x39eef908, "msi_domain_get_virq" },
	{ 0xa916b694, "strnlen" },
	{ 0x618911fc, "numa_node" },
	{ 0x87a21cb3, "__ubsan_handle_out_of_bounds" },
	{ 0x7cd8d75e, "page_offset_base" },
	{ 0xee01eedc, "pci_stop_root_bus" },
	{ 0xad467a31, "irq_get_irq_data" },
	{ 0x4c03a563, "random_kmalloc_seed" },
	{ 0x1ae8835e, "pci_bus_add_devices" },
	{ 0x3199fbeb, "mem_section" },
	{ 0x4dfa8d4b, "mutex_lock" },
	{ 0x9e9fdd9d, "memunmap" },
	{ 0x7f0ef8bc, "dma_sync_wait" },
	{ 0xf66bf83, "pci_scan_bus" },
	{ 0x9ed12e20, "kmalloc_large" },
	{ 0x68bdb9a6, "kthread_stop" },
	{ 0xfef216eb, "_raw_spin_trylock" },
	{ 0xbcab6ee6, "sscanf" },
	{ 0xcefb0c9f, "__mutex_init" },
	{ 0xecac8407, "__memcpy" },
	{ 0xed5c68c6, "proc_mkdir" },
	{ 0x4c62fd7, "__memset" },
	{ 0xfb578fc5, "memset" },
	{ 0x6f511d5e, "param_ops_charp" },
	{ 0x5b8239ca, "__x86_return_thunk" },
	{ 0xec82edc6, "kthread_bind" },
	{ 0xe2d5255a, "strcmp" },
	{ 0xbb9ed3bf, "mutex_trylock" },
	{ 0x15ba50a6, "jiffies" },
	{ 0x41d3957, "kthread_create_on_node" },
	{ 0xb42ee1dd, "seq_read" },
	{ 0x97651e6c, "vmemmap_base" },
	{ 0xdd64e639, "strscpy" },
	{ 0x85df9b6c, "strsep" },
	{ 0x3213f038, "mutex_unlock" },
	{ 0xeae3dfd6, "__const_udelay" },
	{ 0x2cf56265, "__dynamic_pr_debug" },
	{ 0x30eb19e, "remove_proc_entry" },
	{ 0x7ac144ac, "seq_printf" },
	{ 0xe36ab129, "pci_remove_root_bus" },
	{ 0xc07351b3, "__SCT__cond_resched" },
	{ 0xe16cab4a, "boot_cpu_data" },
	{ 0x736dd663, "single_release" },
	{ 0xdc327b3c, "kmalloc_trace" },
	{ 0x54b1fac6, "__ubsan_handle_load_invalid_value" },
	{ 0x754d539c, "strlen" },
	{ 0x77358855, "iomem_resource" },
	{ 0x91b9a4ba, "e820__mapped_any" },
	{ 0x31264a9f, "single_open" },
	{ 0x27864d57, "memparse" },
	{ 0xb5b54b34, "_raw_spin_unlock" },
	{ 0xf9a482f9, "msleep" },
	{ 0xeb233a45, "__kmalloc" },
	{ 0xe2c17b5d, "__SCT__might_resched" },
	{ 0x29ac0981, "kmalloc_caches" },
	{ 0x7ac1254b, "local_clock" },
	{ 0xb2b23fc2, "module_layout" },
};

MODULE_INFO(depends, "");


MODULE_INFO(srcversion, "345DDCA88E940C451180361");
