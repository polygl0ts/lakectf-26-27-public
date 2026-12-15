/* CPU0 starter in C: measure one cache probe and write the latency to output.
   Output memory is 0x10010F00-0x10010F3F (16 little-endian words). Edit and run `make`. */
#include <stdint.h>

#define OUT ((volatile uint32_t *)0x10010f00)
#define CHANNEL ((volatile uint8_t *)0x10010070)   /* cache set 7 */

static inline uint32_t rdcycle(void) {
    uint32_t c;
    __asm__ volatile("rdcycle %0" : "=r"(c));
    return c;
}

static inline void wait_until(uint32_t tick) {
    while (rdcycle() < tick) { }
}

int main(void) {
    wait_until(1024);            /* first broadcast window */
    (void)*CHANNEL;              /* prime */
    wait_until(1024 + 80);       /* probe phase */

    uint32_t t0 = rdcycle();
    (void)*CHANNEL;              /* probe */
    uint32_t t1 = rdcycle();

    OUT[0] = t1 - t0;            /* 3 = hit (bit 0), 12 = miss (bit 1): +1 tick for the lui that builds the address */

    /* TODO: repeat every 128 ticks, build bytes MSB first, and store the
       64 flag bytes at 0x10010F00. */
    return 0;
}
