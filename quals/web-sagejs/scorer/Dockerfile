FROM rust:1.90-bookworm AS builder

WORKDIR /src
COPY Cargo.toml Cargo.lock ./
COPY src ./src
RUN cargo build --locked --release

FROM debian:bookworm-slim

RUN apt-get update \
    && apt-get install -y --no-install-recommends ca-certificates \
    && rm -rf /var/lib/apt/lists/* \
    && useradd --system --uid 10001 scorer \
    && mkdir /data \
    && chown scorer:scorer /data

COPY --from=builder /src/target/release/scorer /usr/local/bin/scorer
COPY config.d /config

USER scorer
ENV RUST_LOG=scorer=info
ENV SCORER_CONFIG_DIR=/config
VOLUME ["/data"]
EXPOSE 3000

ENTRYPOINT ["scorer"]
