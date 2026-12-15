FROM python:3.13-slim@sha256:7249d5587b78209a006dc4a3b5340678f84ea729239193aa559962cd8c1fce50 AS app
RUN pip install --no-cache-dir pycryptodome

FROM pwn.red/jail@sha256:ee52ad5fd6cfed7fd8ea30b09792a6656045dd015f9bef4edbbfa2c6e672c28c
COPY --from=app / /srv

RUN mkdir -p /srv/dev

COPY interogation.py secret.py /srv/app/
COPY run /srv/app/run
RUN chmod 755 /srv/app/run && chmod 644 /srv/app/interogation.py /srv/app/secret.py
