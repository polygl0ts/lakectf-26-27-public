mitigation kernel with patch: 0001-very-secure-patch.patch

bug is buffer overflow in ELF parsing.

the way i solved is to use pocs/linux/kernelctf/CVE-2025-21700_lts_cos_mitigation and port it a bit.

""unintended"" that probably everyone will do is to use the fputs() decrement in kernel .data via rbp pivot to re-play the bug and then do normal ROP

will publish a wu of this on my website soon™

you need to be aware that kernel canary is per-process, so you have to keep the process alive by execve-ing yourself with different ELFs

the jit onegadget is forced in pwn-shrimple
