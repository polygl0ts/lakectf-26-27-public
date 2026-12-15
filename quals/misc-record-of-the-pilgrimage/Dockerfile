FROM python:3.11-slim AS app

FROM pwn.red/jail@sha256:ee52ad5fd6cfed7fd8ea30b09792a6656045dd015f9bef4edbbfa2c6e672c28c

COPY --from=app / /srv

COPY pow.py /srv/app/run
COPY flag.txt /srv/app/flag.txt

RUN chmod 755 /srv/app/run
RUN chmod 644 /srv/app/flag.txt

ENV JAIL_TIME=3000
ENV JAIL_MEM=768M
ENV JAIL_CPU=1000
ENV JAIL_PIDS=10

