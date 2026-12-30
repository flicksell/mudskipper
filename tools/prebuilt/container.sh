#!/bin/sh
# In a container of a distribution: what docs/platforms.md installs, then measure.py.
# Usage: container.sh <label> <kind>
set -eu
label=$1 kind=$2
case $kind in
  deb | deb-release)
    export DEBIAN_FRONTEND=noninteractive
    if [ "$kind" = deb-release ]; then
      # As the release was published: nothing of its updates.
      cat > /etc/apt/sources.list.d/ubuntu.sources <<S
Types: deb
URIs: http://archive.ubuntu.com/ubuntu/
Suites: noble
Components: main universe
Signed-By: /usr/share/keyrings/ubuntu-archive-keyring.gpg
S
      printf 'Package: *\nPin: release a=noble\nPin-Priority: 1001\n' > /etc/apt/preferences.d/release
      apt-get update -q; apt-get dist-upgrade -yq --allow-downgrades > /dev/null
    fi
    apt-get update -q
    apt-get install -yq build-essential git curl perl python3 xorg-dev libwayland-dev libxkbcommon-dev libegl-dev libgl-dev > /dev/null ;;
  rpm)
    dnf install -yq gcc-c++ make git curl perl python3 which libX11-devel libXext-devel libXrandr-devel libXinerama-devel \
      libXcursor-devel libXi-devel wayland-devel libxkbcommon-devel mesa-libGL-devel libglvnd-devel > /dev/null ;;
  apk)
    apk add -q build-base git curl cmake ninja-build perl python3 linux-headers libx11-dev libxext-dev libxrandr-dev \
      libxinerama-dev libxcursor-dev libxi-dev wayland-dev libxkbcommon-dev mesa-dev ;;
esac
git config --global --add safe.directory '*'
python3 /w/tools/prebuilt/measure.py --mud /w/bin/mud --label "$label" --out /w/out
chmod -R a+rwX /w/out
