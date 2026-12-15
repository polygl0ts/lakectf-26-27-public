FROM archlinux@sha256:8435d30c1462f94345c3894ebbeaeecd658fcb284aa41b0bcc5f88728933447f AS builder

RUN echo 'CleanMethod = KeepCurrent' >> /etc/pacman.conf

RUN --mount=type=cache,target=/var/cache/pacman/pkg,sharing=locked \
  --mount=type=bind,source=qemu-vendor,target=/mnt/qemu-pkgs \
  pacman -Syu --noconfirm && \
  pacman -U --noconfirm /mnt/qemu-pkgs/*.pkg.tar.zst && \
  pacman -S --noconfirm python

FROM pwn.red/jail@sha256:ee52ad5fd6cfed7fd8ea30b09792a6656045dd015f9bef4edbbfa2c6e672c28c

COPY --from=builder / /srv
COPY ./deploy/run /srv/app/run
COPY ./deploy/entrypoint.py /srv/app/entrypoint.py
COPY ./deploy/init /srv/app/init
COPY ./deploy/rootfs.cpio /srv/app/rootfs.cpio
COPY ./source/bzImage /srv/app/bzImage
COPY ./source/flag.txt /srv/app/flag.txt

RUN chmod 755 /srv/app/run /srv/app/entrypoint.py && \
    chmod 744 /srv/app/init /srv/app/rootfs.cpio /srv/app/bzImage /srv/app/flag.txt

ENV JAIL_TIME=6300
ENV JAIL_MEM=768M
ENV JAIL_CPU=1000
# qemu has threads galore
ENV JAIL_PIDS=32
ENV JAIL_TMP_SIZE=32M

