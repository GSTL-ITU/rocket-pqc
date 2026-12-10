# rocket-pqc tool images (Ubuntu 24.04, linux/amd64).
#
#   zephyr  Zephyr SDK: riscv64-zephyr-elf GNU toolchain and the host tools
#           (Zephyr's QEMU), west and the Python requirements of the Zephyr
#           release, CMake, Ninja, dtc, gperf, ccache.
#           Builds the app and runs it on qemu_riscv32.
#   full    zephyr + what Chipyard's build-setup.sh expects on the host:
#           Miniforge (conda) and a few packages. JDK, sbt, Verilator, dtc
#           and gcc are not installed here: they come from Chipyard's conda
#           lockfile, and `make hw-setup` (M2) creates that environment in a
#           named volume, because Chipyard's setup step 3 writes libfesvr,
#           Spike and libgloss into it.
#
# The Zephyr version is set only in west.yml; the SDK version is the
# SDK_VERSION file of that Zephyr release. Build from the repository root
# (.dockerignore lets only west.yml into the context):
#
#   make docker-build        # rocket-pqc-zephyr:latest
#   make docker-build-full   # rocket-pqc-full:latest

# the Zephyr release of west.yml; only this one line goes into the images, so
# other edits of west.yml keep the layers below cached
FROM ubuntu:24.04 AS version
COPY west.yml /tmp/west.yml
RUN awk '/- name: zephyr/{f=1} f && /revision:/{print $2; exit}' /tmp/west.yml > /zephyr-version \
    && grep -Eq '^v[0-9]+\.[0-9]+\.[0-9]+$' /zephyr-version


FROM ubuntu:24.04 AS zephyr

ARG DEBIAN_FRONTEND=noninteractive

# Zephyr's Ubuntu dependencies (getting started guide) without the GUI,
# flashing and native_sim (multilib) packages; Zephyr 4.5 needs CMake >= 3.28
# and Python >= 3.12, which is what Ubuntu 24.04 has
RUN apt-get update && apt-get install -y --no-install-recommends \
        bzip2 ca-certificates cmake curl device-tree-compiler file \
        g++ gcc git gperf less libmagic1 make ninja-build python3-dev \
        python3-venv sudo wget xz-utils \
    && rm -rf /var/lib/apt/lists/*

# ccache: Zephyr 4.5 uses it only from version 4.12 on (FindCcache.cmake), Ubuntu
# 24.04 has 4.9.1. The release's static binary; the release has only minisign
# signatures, so the archive's SHA-256 is pinned here
ARG CCACHE_VERSION=4.14.4
ARG CCACHE_SHA256=fd8e69ccb112308b60e4d2af96dab4f862f92118d115a10510bd6bfd8f52285b
RUN set -eu; \
    f=ccache-${CCACHE_VERSION}-linux-x86_64-musl-static; \
    curl -fsSL -o /tmp/$f.tar.xz https://github.com/ccache/ccache/releases/download/v${CCACHE_VERSION}/$f.tar.xz; \
    echo "${CCACHE_SHA256}  /tmp/$f.tar.xz" | sha256sum -c; \
    tar -xJf /tmp/$f.tar.xz -C /tmp; \
    install -m755 /tmp/$f/ccache /usr/local/bin/ccache; \
    rm -rf /tmp/$f /tmp/$f.tar.xz

# the image's "ubuntu" user (UID 1000); the dev container gives it the host
# user's UID. /workspace is the west workspace (a named volume with the
# repository mounted inside); it and the ccache directory are world-writable
# so `make` can also run the container with another UID
RUN echo 'ubuntu ALL=(ALL) NOPASSWD:ALL' > /etc/sudoers.d/ubuntu \
    && mkdir -p /workspace /home/ubuntu/.cache/ccache \
    && chown ubuntu:ubuntu /workspace /home/ubuntu/.cache /home/ubuntu/.cache/ccache \
    && chmod 1777 /workspace /home/ubuntu/.cache/ccache

COPY --from=version /zephyr-version /etc/zephyr-version

# Zephyr SDK: the minimal bundle (setup script and host tools) checked against
# the release's sha256.sum, then only the RISC-V GNU toolchain
RUN set -eu; \
    zv=$(cat /etc/zephyr-version); \
    sdk=$(curl -fsSL https://raw.githubusercontent.com/zephyrproject-rtos/zephyr/$zv/SDK_VERSION); \
    echo "$sdk" > /etc/zephyr-sdk-version; \
    url=https://github.com/zephyrproject-rtos/sdk-ng/releases/download/v$sdk; \
    cd /tmp; \
    curl -fsSLO $url/zephyr-sdk-${sdk}_linux-x86_64_minimal.tar.xz; \
    curl -fsSLO $url/sha256.sum; \
    sha256sum -c --ignore-missing sha256.sum; \
    tar -xf zephyr-sdk-${sdk}_linux-x86_64_minimal.tar.xz -C /opt; \
    mv /opt/zephyr-sdk-$sdk /opt/zephyr-sdk; \
    /opt/zephyr-sdk/setup.sh -t riscv64-zephyr-elf -h; \
    rm -f /tmp/zephyr-sdk-*.tar.xz /tmp/sha256.sum

# west and Zephyr's Python requirements (base and build-test; run-test adds
# pyocd, OpenCV and others that we do not need), taken from the same release
RUN set -eu; \
    zv=$(cat /etc/zephyr-version); \
    python3 -m venv /opt/venv; \
    for f in base build-test; do \
        curl -fsSL -o /tmp/requirements-$f.txt \
            https://raw.githubusercontent.com/zephyrproject-rtos/zephyr/$zv/scripts/requirements-$f.txt; \
    done; \
    /opt/venv/bin/pip install --no-cache-dir -r /tmp/requirements-base.txt -r /tmp/requirements-build-test.txt; \
    rm /tmp/requirements-*.txt

ENV PATH=/opt/venv/bin:${PATH} \
    ZEPHYR_SDK_INSTALL_DIR=/opt/zephyr-sdk \
    CCACHE_DIR=/home/ubuntu/.cache/ccache \
    LANG=C.UTF-8 \
    ROCKET_PQC_CONTAINER=1

USER ubuntu
WORKDIR /workspace/rocket-pqc
CMD ["bash"]


FROM zephyr AS full

ARG DEBIAN_FRONTEND=noninteractive
ARG MINIFORGE_VERSION=26.9.4-2

USER root

# host packages of Chipyard's own (CI) Dockerfile that the zephyr stage does
# not have yet; the FireSim/ssh/network ones are left out
RUN apt-get update && apt-get install -y --no-install-recommends \
        bc build-essential findutils gzip patch procps tar unzip \
    && rm -rf /var/lib/apt/lists/*

# Miniforge at /opt/conda, checked against its .sha256. Only condabin (the
# `conda` command) goes on PATH, so the base environment's Python does not
# shadow the Zephyr venv. envs/ and pkgs/ are named volumes in the containers
# (the Chipyard environment, the package cache)
RUN set -eu; \
    f=Miniforge3-${MINIFORGE_VERSION}-Linux-x86_64.sh; \
    url=https://github.com/conda-forge/miniforge/releases/download/${MINIFORGE_VERSION}; \
    cd /tmp; \
    curl -fsSLO $url/$f; \
    curl -fsSLO $url/$f.sha256; \
    sha256sum -c $f.sha256; \
    bash $f -b -p /opt/conda; \
    rm -f $f $f.sha256; \
    /opt/conda/bin/conda clean -afy; \
    mkdir -p /opt/conda/envs /opt/conda/pkgs /home/ubuntu/.cache/coursier; \
    chown ubuntu:ubuntu /opt/conda/envs /opt/conda/pkgs /home/ubuntu/.cache/coursier; \
    chmod 1777 /opt/conda/envs /opt/conda/pkgs /home/ubuntu/.cache/coursier

ENV PATH=${PATH}:/opt/conda/condabin

# FPGA flow: Vivado is the host's installation, mounted read-only at /xilinx
# (make fpga-*). Even in batch mode it needs these libraries (found with ldd
# on Vivado/lib/lnx64.o) and an en_US.UTF-8 locale.
RUN apt-get update && apt-get install -y --no-install-recommends \
        libelf1t64 libpixman-1-0 libpng16-16t64 libunwind8 libx11-6 locales \
    && rm -rf /var/lib/apt/lists/* \
    && sed -i 's/^# *en_US.UTF-8/en_US.UTF-8/' /etc/locale.gen && locale-gen

# Digilent board files (MIT): fpga-shells sets the project's BOARD_PART to
# digilentinc.com:nexys_video:part0:1.1. Vivado_init.tcl adds them to Vivado's
# board repository; ~/.Xilinx is writable for any UID (Vivado writes there).
ARG DIGILENT_BOARDS_COMMIT=d8d43ed9f3f7e367ee3de82782ed601d88305677
ARG DIGILENT_BOARDS_SHA256=58ae196e309c3df1627500b1bfb9124e83b33da76097c94ad8301a616acce9b6
RUN set -eu; \
    cd /tmp; \
    curl -fsSL -o boards.tar.gz \
        https://github.com/Digilent/vivado-boards/archive/${DIGILENT_BOARDS_COMMIT}.tar.gz; \
    echo "${DIGILENT_BOARDS_SHA256}  boards.tar.gz" | sha256sum -c -; \
    mkdir -p /opt/digilent-boards; \
    tar -xzf boards.tar.gz -C /opt/digilent-boards --strip-components=1; \
    rm boards.tar.gz; \
    for d in /home/ubuntu/.Xilinx/Vivado /home/ubuntu/.Xilinx/Vivado/2025.2; do \
        mkdir -p $d; \
        echo 'set_param board.repoPaths [list /opt/digilent-boards/new/board_files]' > $d/Vivado_init.tcl; \
    done; \
    chown -R ubuntu:ubuntu /home/ubuntu/.Xilinx; \
    find /home/ubuntu/.Xilinx -type d -exec chmod 1777 {} +

USER ubuntu
