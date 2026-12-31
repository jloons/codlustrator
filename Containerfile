# Multi-stage Containerfile compatible with Podman and Docker.
# Build locally:
#   podman build -t codlustrator:local -f Containerfile .
#   docker build -t codlustrator:local -f Containerfile .

FROM docker.io/library/debian:trixie-slim AS builder

RUN apt-get update && apt-get install -y --no-install-recommends \
      clang \
      scons \
      python3 \
      ca-certificates \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /src
COPY SConstruct VERSION ./
COPY cli ./cli
COPY core ./core
COPY libs ./libs
COPY skills ./skills
COPY tests ./tests
COPY thirdparty ./thirdparty

RUN scons mode=release -j"$(nproc)" \
    && strip build/release/bin/codlustrator

FROM docker.io/library/debian:trixie-slim AS runtime

LABEL org.opencontainers.image.title="codlustrator" \
      org.opencontainers.image.description="Declarative multi-file 2D vector illustration and animation engine" \
      org.opencontainers.image.source="https://github.com/jloons/codlustrator" \
      org.opencontainers.image.url="https://github.com/jloons/codlustrator" \
      org.opencontainers.image.licenses="MIT"

RUN apt-get update && apt-get install -y --no-install-recommends \
      libstdc++6 \
      git \
      ca-certificates \
      fonts-dejavu-core \
      fonts-liberation \
    && rm -rf /var/lib/apt/lists/*

COPY --from=builder /src/build/release/bin/codlustrator /usr/local/bin/codlustrator

WORKDIR /work
ENTRYPOINT ["/usr/local/bin/codlustrator"]
