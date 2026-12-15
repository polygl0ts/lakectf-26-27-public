/*
 * interface to /dev/npu
 */

#ifndef SANDWICH_NPU_UAPI_H
#define SANDWICH_NPU_UAPI_H

#include <linux/types.h>
#include <linux/ioctl.h>

#define NPU_IOC_MAGIC 'N'

/* NPU_SUBMIT: load model into npu processor */
struct npu_submit {
	__u32 model_len;  
	__u64 model;       
	__u64 digest;      
};

/* NPU_RUN: run interference on npu processor */
struct npu_run {
	__u32 count;
	__u64 tickets;
};

#ifndef NPU_RES_NONE
#define NPU_RES_NONE    0ULL                   
#define NPU_RES_SUCCESS 0x4e5055524553ULL      
#define NPU_RES_BADNODE 0x4e5055424144ULL      
#endif

/* NPU_GET_RESULT: fetch one frame's result by ticket. */
struct npu_result {
	__u32 ticket;   
	__u64 scalar;   
	__u64 status;   
	__u64 output;   
};

#define NPU_PING        _IO(NPU_IOC_MAGIC, 0)
#define NPU_SUBMIT      _IOWR(NPU_IOC_MAGIC, 1, struct npu_submit)
#define NPU_RUN         _IOWR(NPU_IOC_MAGIC, 2, struct npu_run)
#define NPU_GET_RESULT  _IOWR(NPU_IOC_MAGIC, 4, struct npu_result)

#define NPU_BLOCK_BYTES 4096

#define NPU_MAX_ARM 8

#define NPU_OUT_FRAME_BYTES 480

#define NPU_DEV_NODE "/dev/npu"

#endif
