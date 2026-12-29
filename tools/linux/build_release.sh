#!/bin/sh
# Builds the Linux release, WildSide-<version>-linux-x86_64 as .tar.gz and .AppImage, into dist/. Run as root in the
# repository, after tools/linux/setup_env.sh. The version is the one of CMakeLists.txt: check it first.
#
#   sh tools/linux/build_release.sh [TREE]
#
# What it downloads (SDL, a portable Python, the AppImage tools) is kept in the tree, at fixed versions and checksums.
set -eu
tree=${1:-/opt/wildside-jammy}
repo=$(cd "$(dirname "$0")/../.." && pwd)
mkdir -p "$tree/src" "$tree/work"
cp /etc/resolv.conf "$tree/etc/resolv.conf"
# a mount namespace of its own: the mounts are gone when the command ends
unshare -m sh -c "mount -t proc proc '$tree/proc' && mount --rbind /dev '$tree/dev' && mount --bind '$repo' '$tree/src' &&
    chroot '$tree' /usr/bin/env -i HOME=/root PATH=/usr/sbin:/usr/bin:/sbin:/bin sh /src/tools/linux/in_tree.sh"
