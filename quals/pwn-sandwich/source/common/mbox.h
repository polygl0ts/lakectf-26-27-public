/*
 *
 * THIS IS MOSTLY PLUMBING TO CONNECT AP to NPU
 *
 */
#ifndef SANDWICH_MBOX_H
#define SANDWICH_MBOX_H

#ifdef __KERNEL__
#include <linux/types.h>
#else
#include <stdint.h>
#endif

#define IVSHMEM_VENDOR_ID 0x1af4
#define IVSHMEM_DEVICE_ID 0x1110

#define MBOX_REGION_SIZE  (16u << 20)   
#define MBOX_CTRL_OFF     0x00000u      
#define MBOX_H2C_OFF      0x01000u      
#define MBOX_C2H_OFF      0x09000u      
#define MBOX_OUT_OFF      0x0a000u      
#define MBOX_DATA_OFF     0x10000u      
#define MBOX_DATA_SIZE    (MBOX_REGION_SIZE - MBOX_DATA_OFF)

#define MBOX_OUT_FRAMES   8u            
#define MBOX_OUT_FRAME_SZ 480u          
#define MBOX_OUT_BYTES    (MBOX_OUT_FRAMES * MBOX_OUT_FRAME_SZ)

#define MBOX_ERRTXT_OFF      0x0b000u
#define MBOX_ERRTXT_TEXT_OFF 0x40u
#define MBOX_ERRTXT_LEN      248u

#define MBOX_RING_SLOTS   32u           
#define MBOX_MAGIC        0x53414e4457494348ULL  
#define MBOX_ABI_VERSION  1u

enum mbox_type {
	MSG_NONE = 0,
	MSG_PING,      /* host -> coproc liveness check              */
	MSG_PONG,      /* coproc -> host liveness reply              */
	MSG_LOAD,      /* host -> coproc: load model   */
	MSG_LOADED,    /* coproc -> host: load model done         */
	MSG_PROCESS,   /* host -> coproc: run inference              */
	MSG_RESULT,    /* coproc -> host: inference result              */
	MSG_UNLOAD,    /* host -> coproc: unload model         */
};

#ifndef NPU_RES_NONE
#define NPU_RES_NONE    0ULL                   
#define NPU_RES_SUCCESS 0x4e5055524553ULL      
#define NPU_RES_BADNODE 0x4e5055424144ULL      
#endif

struct mbox_msg {
	uint32_t type;      
	uint32_t msgid;     
	uint32_t session;   
	uint32_t status;    
	uint32_t arg0;      
	uint32_t arg1;
	uint32_t arg2;
	uint32_t arg3;
	uint64_t val0;      
	uint64_t val1;
	uint64_t rsv[2];
};

struct mbox_ring {
	uint32_t head;      
	uint32_t tail;      
};

struct mbox_ctrl {
	uint64_t magic;         
	uint32_t abi_version;   
	uint32_t fw_ready;      
	struct mbox_ring h2c;   
	struct mbox_ring c2h;   
	uint32_t model_len;     
	uint32_t rsv[9];
};

#endif
