# Build image for the Linux x64 port: Ubuntu 24.04 with clang 19 (the SDK needs std::expected, which
# clang 18 with libstdc++ 13 does not have), libstdc++ 14 and the SDL3 / Vulkan development packages.
#   docker build -t gow2-linux-build linux
FROM ubuntu:24.04
ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update && apt-get install -y --no-install-recommends \
    ca-certificates git python3 python3-pip pkg-config cmake ninja-build rsync file xz-utils wget gnupg \
    libvulkan-dev vulkan-tools mesa-vulkan-drivers \
    libx11-dev libxext-dev libxrandr-dev libxcursor-dev libxi-dev libxss-dev libxfixes-dev libxtst-dev \
    libxinerama-dev libxxf86vm-dev libx11-xcb-dev libxcb1-dev libxcb-xkb-dev libxcb-keysyms1-dev \
    libxcb-icccm4-dev libxcb-randr0-dev libxcb-util-dev libxcb-xinput-dev libxkbcommon-dev \
    libxkbcommon-x11-dev libwayland-dev wayland-protocols libdecor-0-dev libasound2-dev libpulse-dev \
    libpipewire-0.3-dev libudev-dev libdbus-1-dev libdrm-dev libgbm-dev libegl-dev libgl-dev \
    libglu1-mesa-dev libibus-1.0-dev libsndio-dev libusb-1.0-0-dev libgtk-3-dev libsamplerate0-dev \
    zlib1g-dev libfontconfig-dev libfreetype-dev \
 && wget -qO /etc/apt/trusted.gpg.d/apt.llvm.org.asc https://apt.llvm.org/llvm-snapshot.gpg.key \
 && echo "deb http://apt.llvm.org/noble/ llvm-toolchain-noble-19 main" > /etc/apt/sources.list.d/llvm19.list \
 && apt-get update && apt-get install -y --no-install-recommends clang-19 lld-19 llvm-19 libstdc++-14-dev g++-14 \
 && update-alternatives --install /usr/bin/clang clang /usr/bin/clang-19 100 \
 && update-alternatives --install /usr/bin/clang++ clang++ /usr/bin/clang++-19 100 \
 && rm -rf /var/lib/apt/lists/*
WORKDIR /work
