FROM pwn.red/jail@sha256:ee52ad5fd6cfed7fd8ea30b09792a6656045dd015f9bef4edbbfa2c6e672c28c
COPY --from=debian:bookworm-slim / /srv
COPY chall vm_data flag /srv/app/
RUN mv /srv/app/chall /srv/app/run
