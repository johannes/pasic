# syntax=docker/dockerfile:1
FROM ghcr.io/silkeh/clang:21

# Install any missing utilities (image already includes clang/cmake/build tools)
RUN apt-get update && \
    DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
        ninja-build \
        git \
        && \
    apt-get clean && \
    rm -rf /var/lib/apt/lists/*

WORKDIR /workspace


