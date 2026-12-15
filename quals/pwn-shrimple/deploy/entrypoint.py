#!/usr/bin/env python3
"""
Not (supposed to be) vulnerable.

It does what it says it does.
"""

import base64
import binascii
import subprocess
import sys
import tempfile
import threading
import uuid
from pathlib import Path
from time import sleep

RUNS = 20
NEEDED_STABILITY_PCT = 70
TIMEOUT = 300

HERE = Path(__file__).resolve().parent
# these are same as ./run.sh
APPEND = (
    "console=ttyS0 kaslr quiet panic=-1 oops=panic panic_on_warn=1 pti=on"
    " loadpin.exclude=kernel-module randomize_kstack_offset=on"
)
QEMU = (
    "/usr/bin/qemu-system-x86_64 -m 256M -cpu qemu64,+smep,+smap -smp 1"
    f" -kernel {HERE / 'bzImage'} -nographic -monitor /dev/null -no-reboot"
).split()


def entry(name_: str, mode: int, data: bytes) -> bytes:
    """
    Horrible hack of appending files to a cpio.
    """
    name = name_.encode() + b"\0"
    header = b"070701" + b"".join(
        b"%08x" % f for f in (1, mode, 0, 0, 1, 0, len(data), 0, 0, 0, 0, len(name), 0)
    )

    def pad(b):
        return b + b"\0" * (-len(b) % 4)

    return pad(header + name) + pad(data)


def initrd(exploit: bytes, flag: bytes) -> bytes:
    """
    Make a rootfs with the proper exploit and flag.
    """
    return (
        (HERE / "rootfs.cpio").read_bytes()
        + entry("init", 0o100755, (HERE / "init").read_bytes())
        + entry("exploit", 0o100755, exploit)
        + entry("root/flag.txt", 0o100400, flag + b"\n")
        + entry("TRAILER!!!", 0, b"")
    )


def run(exploit: bytes, flag: bytes) -> int:
    """
    Run an exploit and yoink its flag from stdout.
    """
    with tempfile.NamedTemporaryFile(suffix=".cpio") as image:
        image.write(initrd(exploit, flag))
        image.flush()
        qemu = subprocess.Popen(
            QEMU + ["-append", APPEND, "-initrd", image.name],
            stdin=subprocess.DEVNULL,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
        )
        assert qemu.stdout
        deadline = threading.Timer(TIMEOUT, qemu.kill)
        deadline.start()
        won = 0
        for line in qemu.stdout:
            sys.stdout.buffer.write(line)
            sys.stdout.flush()
            if flag in line:
                won = 1
                break
        deadline.cancel()
        qemu.kill()
        qemu.wait()
        return won


def main() -> None:
    print("> Mom, can we have kernelCTF?")
    print("< We have kernelCTF at home.")
    print("[kernelCTF at home]:")
    print()
    print(f"As are the rules, your exploit will need to prove {NEEDED_STABILITY_PCT}% stability across {RUNS} runs to get the flag.")
    print("You have five minutes max for each run (but uh, if you don't want to wait around for 1.5 hours maybe don't push it).")
    print("   ( https://google.github.io/security-research/kernelctf/rules.html#:~:text=Submissions%20must%20achieve%20at%20least%2070%25%20stability%20based%20on%2020%20exploit%20runs%2E )  ")
    print()
    print("Gimme the base64 of your exploit here, then a new line, and i'll run everything for you:", flush=True)
    b64 = ""
    for line in sys.stdin:
        if not line.strip():
            break
        b64 += line.strip()
    try:
        exploit = base64.b64decode(b64)
    except binascii.Error:
        sys.exit(
             "bad base64. when it happened to me i was doing 'base64 -w0 exploit | kitten clipboard', but actually\n"
             "the -w0 causes the terminal to cut the text off at 4095 chars. just without -w0 works."
         )

    niceout = "\n\n\n~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~\n"
    
    wins = 0
    for i in range(1, RUNS + 1):
        print(f"run {i}/{RUNS} starting....", flush=True)
        sleep(2)

        flag = f"EPFL{{{uuid.uuid4()}}}".encode()
        won = run(exploit, flag)
        wins += won

        if won:
            niceout += f"run {i}/{RUNS} SUCCESS! stability: {wins / i * 100}%. flag retrieved: {flag.decode()}\n"
        else:
            niceout += f"run {i}/{RUNS} FAILURE! stability: {wins / i * 100}%\n"
        print(niceout, flush=True)

    print("~~ done ~~")
    print()

    print(f"\ntotal stability: {wins / RUNS * 100}%")
    if wins / RUNS * 100 >= NEEDED_STABILITY_PCT:
        print("time for the real thing?")
        print((HERE / "flag.txt").read_text())
    else:
        print("not stable enough, sorry!")


if __name__ == "__main__":
    main()
