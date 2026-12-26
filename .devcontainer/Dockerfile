# Everything needed to build the firmware, with every download pinned.
#
# To upgrade Zephyr, change together: ../west.yml, ZEPHYR_COMMIT, SDK_VERSION,
# sdk.sha256, cmake.kits.json, and requirements.in (then regenerate requirements.txt).

FROM ubuntu:24.04@sha256:541f4bc68ba6724c7bbf055e3f8e9fd1be134f690a5521a22e7904249ed82f09

# Ubuntu packages as they were at this moment.
ARG UBUNTU_SNAPSHOT=20261220T000000Z
ARG SDK_VERSION=1.0.1
# The commit that the Zephyr tag in west.yml must resolve to (v4.5.1).
ARG ZEPHYR_COMMIT=4e66dbffab0d56bca34990519c5d1cdcc98dcf36

ENV DEBIAN_FRONTEND=noninteractive LANG=C.UTF-8

# The base image has no CA certificates yet, so TLS checks are off for the first
# install only. apt still verifies Ubuntu's signatures on every package.
RUN sed -i "s|^URIs:.*|URIs: https://snapshot.ubuntu.com/ubuntu/${UBUNTU_SNAPSHOT}/|" \
        /etc/apt/sources.list.d/ubuntu.sources \
    && apt-get -o Acquire::https::Verify-Peer=false update \
    && apt-get -o Acquire::https::Verify-Peer=false install -y --no-install-recommends ca-certificates \
    && apt-get install -y --no-install-recommends \
        ccache clang-format clangd cmake curl device-tree-compiler file g++ g++-multilib gcc \
        gcc-multilib git gperf less libmagic1 make ninja-build poppler-utils procps python3 \
        python3-dev python3-venv ripgrep socat wget xz-utils \
    && rm -rf /var/lib/apt/lists/*

COPY .devcontainer/sdk.sha256 /tmp/sdk.sha256
# SDK 1.x expects GNU toolchains in its gnu/ folder.
RUN set -e; cd /tmp; \
    base=https://github.com/zephyrproject-rtos/sdk-ng/releases/download/v${SDK_VERSION}; \
    for file in $(awk '{ print $2 }' sdk.sha256); do wget -nv "$base/$file"; done; \
    sha256sum -c sdk.sha256; \
    tar -xf zephyr-sdk-${SDK_VERSION}_linux-x86_64_minimal.tar.xz -C /opt --no-same-owner; \
    mkdir -p /opt/zephyr-sdk-${SDK_VERSION}/gnu; \
    for file in toolchain_gnu_*.tar.xz; do \
        tar -xf "$file" -C /opt/zephyr-sdk-${SDK_VERSION}/gnu --no-same-owner; \
    done; \
    rm -f ./*.tar.xz sdk.sha256

COPY .devcontainer/requirements.txt /tmp/requirements.txt
RUN python3 -m venv /opt/venv \
    && /opt/venv/bin/pip install --no-cache-dir --require-hashes -r /tmp/requirements.txt \
    && rm /tmp/requirements.txt

ENV PATH=/opt/venv/bin:/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin \
    ZEPHYR_BASE=/workspaces/zephyr \
    ZEPHYR_TOOLCHAIN_VARIANT=zephyr \
    ZEPHYR_SDK_INSTALL_DIR=/opt/zephyr-sdk-${SDK_VERSION}

# Espressif's QEMU, which can emulate the ESP32-S3. Needs its own libraries.
ARG QEMU_VERSION=9.2.2-20260417
ARG QEMU_SHA256=0eecb2a34a5586c0e59110f77b9343b7b336e82fdb0e1a30e1dc1bab8a547e35
RUN apt-get update \
    && apt-get install -y --no-install-recommends libgcrypt20 libpixman-1-0 libsdl2-2.0-0 libslirp0 \
    && rm -rf /var/lib/apt/lists/*
RUN set -e; cd /tmp; \
    file=qemu-xtensa-softmmu-esp_develop_$(echo "$QEMU_VERSION" | tr - _)-x86_64-linux-gnu.tar.xz; \
    wget -nv "https://github.com/espressif/qemu/releases/download/esp-develop-${QEMU_VERSION}/$file"; \
    echo "${QEMU_SHA256}  $file" | sha256sum -c -; \
    tar -xf "$file" -C /opt --no-same-owner; \
    rm "$file"
ENV ESPRESSIF_QEMU_PATH=/opt/qemu/bin

# CodeQL and its MISRA C++:2023 rules. CodeQL's licence covers open-source projects only.
# The rules release says which CodeQL version it needs, so change both together.
ARG CODEQL_VERSION=2.23.9
ARG CODEQL_SHA256=0e3045fecbc325ebca368fc5536b04dc4f9b0cebf83bc412e4c8a78bc0a9fc43
ARG CODEQL_MISRA_VERSION=2.63.0
ARG CODEQL_MISRA_SHA256=897f8bfb5a13683ad611fcdd07e4cd2cd96ab3973253c439ea6fc8882b32c8cc
RUN set -e; mkdir /tmp/codeql; cd /tmp/codeql; \
    wget -nv -O codeql.tar.gz https://github.com/github/codeql-action/releases/download/codeql-bundle-v${CODEQL_VERSION}/codeql-bundle-linux64.tar.gz; \
    wget -nv -O packs.zip https://github.com/github/codeql-coding-standards/releases/download/v${CODEQL_MISRA_VERSION}/coding-standards-codeql-packs.zip; \
    echo "${CODEQL_SHA256}  codeql.tar.gz" | sha256sum -c -; \
    echo "${CODEQL_MISRA_SHA256}  packs.zip" | sha256sum -c -; \
    tar -xzf codeql.tar.gz -C /opt --no-same-owner; \
    python3 -m zipfile -e packs.zip packs; \
    mkdir /opt/codeql-misra; \
    tar -xzf packs/misra-cpp-coding-standards.tgz -C /opt/codeql-misra --no-same-owner; \
    cd /; rm -rf /tmp/codeql
ENV PATH=/opt/codeql:$PATH

# Fail the build if any of these tools doesn't work.
RUN set -e; \
    codeql version; \
    test -f /opt/codeql-misra/qlpack.yml; \
    clang-tidy --version; \
    cppcheck --version; \
    python3 -c 'import natsort'; \
    imgtool version; \
    ${ESPRESSIF_QEMU_PATH}/qemu-system-xtensa -machine help | grep -w esp32s3

# Zephyr pins the exact commit of each module it uses.
COPY west.yml /workspaces/local/west.yml
WORKDIR /workspaces
RUN west init -l local \
    && west update --narrow -o=--depth=1 \
    && test "$(git -C zephyr rev-parse HEAD)" = "$ZEPHYR_COMMIT"
# Espressif's closed-source Wi-Fi libraries, which the web version needs. This accepts their
# licence: modules/hal/espressif/zephyr/blobs/license.txt. west checks their checksums.
# Zephyr's Wi-Fi driver refuses to build unless the libraries for all chips are there.
RUN west blobs fetch hal_espressif --auto-accept \
    && test -f modules/hal/espressif/zephyr/blobs/lib/esp32s3/libnet80211.a

WORKDIR /workspaces/local
