FROM archlinux@sha256:8435d30c1462f94345c3894ebbeaeecd658fcb284aa41b0bcc5f88728933447f AS builder

RUN echo 'CleanMethod = KeepCurrent' >> /etc/pacman.conf

RUN --mount=type=cache,target=/var/cache/pacman/pkg,sharing=locked \
  --mount=type=bind,source=qemu-vendor,target=/mnt/qemu-pkgs \
  pacman -Syu --noconfirm && \
  pacman -U --noconfirm /mnt/qemu-pkgs/*.pkg.tar.zst && \
  pacman -S --noconfirm cpio


COPY base-initramfs.cpio flag /build/
RUN set -eu; d="$(mktemp -d)"; cp /build/flag "$d/flag"; \
    ( cat /build/base-initramfs.cpio; cd "$d" && echo flag | cpio -o -H newc ) > /build/rootfs.cpio

FROM pwn.red/jail@sha256:ee52ad5fd6cfed7fd8ea30b09792a6656045dd015f9bef4edbbfa2c6e672c28c

COPY --from=builder / /srv
COPY run run.sh bzImage firmware.elf /srv/app/
COPY --from=builder /build/rootfs.cpio /srv/app/rootfs.cpio

RUN chmod 755 /srv/app/run /srv/app/run.sh && \
    chmod 744 /srv/app/bzImage /srv/app/firmware.elf /srv/app/rootfs.cpio

ENV JAIL_TIME=600
ENV JAIL_MEM=1200M
ENV JAIL_CPU=1200
ENV JAIL_PIDS=32
ENV JAIL_TMP_SIZE=64M
