# syntax=docker/dockerfile:1
FROM ghcr.io/silkeh/clang:21

# Install any missing utilities (image already includes clang/cmake/build tools).
# libpulse0/libasound2t64: optional, let PLAY/SOUND reach the host's sound
# server through ./pasic-run (DEPENDENCIES.md).
RUN apt-get update && \
    DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
        ninja-build \
        git \
        php8.4-dev \
        php8.4-cli \
        libpulse0 \
        libasound2t64 \
        && \
    apt-get clean && \
    rm -rf /var/lib/apt/lists/*

WORKDIR /workspace


