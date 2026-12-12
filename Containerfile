FROM docker.io/library/debian:bookworm-slim
RUN apt-get update && apt-get install -y --no-install-recommends build-essential gcc-arm-linux-gnueabi libc6-dev-armel-cross ca-certificates curl cpio python3 device-tree-compiler kmod xz-utils zstd gzip libbluetooth-dev qemu-user && rm -rf /var/lib/apt/lists/*
WORKDIR /work
