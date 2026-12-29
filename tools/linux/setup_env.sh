#!/bin/sh
# Prepares, once, what the Linux release is built in: an Ubuntu 22.04 tree of its own, so that the programs run on
# distributions as old as that. Run as root on a Debian or Ubuntu system (WSL included):
#
#   sh tools/linux/setup_env.sh [TREE]
set -eu
tree=${1:-/opt/wildside-jammy}
packages="ca-certificates curl file xz-utils g++-12 gcc-12 cmake ninja-build pkg-config libasound2-dev libpulse-dev
    libpipewire-0.3-dev libx11-dev libxext-dev libxrandr-dev libxcursor-dev libxfixes-dev libxi-dev libxss-dev
    libxtst-dev libxkbcommon-dev libwayland-dev wayland-protocols libdecor-0-dev libdrm-dev libgbm-dev libgl1-mesa-dev
    libegl1-mesa-dev libdbus-1-dev libibus-1.0-dev libudev-dev"

if [ ! -x "$tree/usr/bin/apt-get" ]; then
    command -v debootstrap >/dev/null || { apt-get update; apt-get install -y debootstrap ubuntu-keyring; }
    debootstrap --variant=minbase jammy "$tree" http://archive.ubuntu.com/ubuntu
fi
for pocket in jammy jammy-updates; do
    echo "deb http://archive.ubuntu.com/ubuntu $pocket main universe"
done >"$tree/etc/apt/sources.list"
cp /etc/resolv.conf "$tree/etc/resolv.conf"
# a mount namespace of its own: the mounts are gone when the command ends
unshare -m sh -c "mount -t proc proc '$tree/proc' && mount --rbind /dev '$tree/dev' &&
    chroot '$tree' /usr/bin/env DEBIAN_FRONTEND=noninteractive sh -c 'apt-get update && apt-get install -y $(echo $packages)'"
echo "ready: $tree"
