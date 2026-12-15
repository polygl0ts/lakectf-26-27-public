/*
 * neural information model format
*/
#ifndef SANDWICH_NIM_H
#define SANDWICH_NIM_H

#ifdef __KERNEL__
#include <linux/types.h>
#else
#include <stdint.h>
#endif

#define NIM_MAGIC   0x314d494eu   /* NIM1 */
#define NIM_VERSION 1u

struct nim_header {
	uint32_t magic;       
	uint32_t version;     
	uint32_t node_off;    
	uint32_t node_count;  
	uint32_t rsv[4];
};

struct nim_node {
	uint32_t slot;        
	uint32_t flags;       
	uint64_t value;       
};

#define NIM_DIGEST_ROUNDS 48u

static inline uint64_t nim_digest_fold(uint64_t d, uint64_t value, uint32_t flags)
{
	uint64_t v = value + flags;
	uint32_t r;

	for (r = 0; r < NIM_DIGEST_ROUNDS; r++) {
		d = (d + v) * 0x100000001b3ULL;
		d ^= d >> 11;
		d = (d << 17) | (d >> 47);
	}
	return d;
}

#define FW_BAR_ADDR     0x10000000ULL
#define FW_MAX_OBJECTS  64u
#define FW_NUM_CMDS     8u

#endif
