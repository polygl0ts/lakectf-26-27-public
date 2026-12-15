# Sheaf reclaim under SLAB_VIRTUAL — measured findings (dev-only)

Harness: build/sheafprobe (kmalloc-512 UAF peephole) + build/sheaftest
(unprivileged, seccomp'd). Kernel: 7.2.13 + SLAB_VIRTUAL + sheaves, -smp1.
Only maple_node and vm_area_struct request sheaves (capacity 32 -> 288B sheaf
struct -> kmalloc-512). The old scalar-only request block was kmalloc-512.

## 1. Single-hole landing is ~1% and not reproducible
`grow` strategy (sustained maple/vma allocation AFTER the hole is freed — the
only pressure that drives alloc_empty_sheaf, the sole call that kmallocs a sheaf
struct into kmalloc-512):

    grow 1200x16 -> 1/16     grow 900x40 -> 0/40
    grow 2200x30 -> 0/30     grow 1200x16 -> 0/16     => 1/102 total (~1%)

When it lands the WRITE primitive works: poke objects[1] -> handed out as a
maple node -> canary CONSUMED (1/1). The primitive is real; the landing is not.

## 2. Cheap in-process retry is impossible
alloc_empty_sheaf fires only on NET (monotonic) allocation that drains the
per-node barn (MAX 10 full + 10 empty sheaves). Balanced alloc+free churn keeps
the barn populated -> 0 landings:

    grow + ring-buffer churn, 300 attempts -> 0/300

Monotonic draining is bounded by max_map_count (~65530 VMAs), so each address
space has a finite drain budget; past it, pressure dies. Retrying therefore
needs a fresh barn-drain (new process) per attempt, each still ~1%.

## 3. Multi-hole + oracle-select CRASHES the kernel under SLAB_VIRTUAL
The only way to beat ~1% is to hold many dangling holes and scan them after one
drain (a drain fires dozens of sheaf allocs; catch them in bulk). Measured:

    multi 512 holes, one 30000-VMA drain, then scan ->
    BUG: unable to handle page fault for fffffe8f3bae3a10 (SLAB region),
    in the oracle read (sh->cache), kernel dead, irqs disabled.

The drain frees whole kmalloc-512 slabs; SLAB_VIRTUAL unmaps those virtual
pages and never remaps them. A dangling hole on a reclaimed slab is not
stale-but-readable (as on a stock kernel) — reading it is an unrecoverable
kernel fault. So the read-oracle that would compensate for the 1% landing is
itself fatal. The shipping exploit avoids this only because it reclaims each
hole with a controlled object BEFORE reading (guard-safe, in-object); the
sheaf-retry loop cannot, because the sheaf landing is exactly the uncontrolled
reclamation it would need to probe.

## Verdict
SLAB_VIRTUAL defeats the sheaf route twice: (a) landing a sheaf in a chosen
hole is a ~1% barn-state lottery, and (b) the oracle-retry strategy that would
rescue a low-probability primitive is made fatal by unmap-on-free. Not a viable
intended path. Keep the deterministic keyctl chain. Documented as a defeated
avenue in solve/WRITEUP.md.
