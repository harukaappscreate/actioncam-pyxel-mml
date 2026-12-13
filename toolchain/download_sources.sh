#!/bin/sh
set -eu
SCRIPT_DIR=$(cd "$(dirname "$0")" && pwd)
W="$SCRIPT_DIR/src"
mkdir -p "$W"

get() {
  name="$1"
  url="$2"
  sha="$3"
  if [ ! -f "$W/$name" ]; then
    curl -fL --retry 3 -o "$W/$name.part" "$url"
    mv "$W/$name.part" "$W/$name"
  fi
  echo "$sha  $W/$name" | shasum -a 256 -c - >/dev/null
}

get binutils-2.43.1.tar.xz \
  https://ftp.gnu.org/gnu/binutils/binutils-2.43.1.tar.xz \
  13f74202a3c4c51118b797a39ea4200d3f6cfbe224da6d1d95bb938480132dfd

get gcc-14.2.0.tar.xz \
  https://ftp.gnu.org/gnu/gcc/gcc-14.2.0/gcc-14.2.0.tar.xz \
  a7b39bc69cbf9e25826c5a60ab26477001f7c08d85cec04bc0e29cabed6f3cc9

[ -d "$W/binutils-2.43.1" ] || tar -C "$W" -xf "$W/binutils-2.43.1.tar.xz"
[ -d "$W/gcc-14.2.0" ] || tar -C "$W" -xf "$W/gcc-14.2.0.tar.xz"

cd "$W/gcc-14.2.0"
if [ ! -e gmp ]; then
  ./contrib/download_prerequisites
fi
echo "Toolchain sources downloaded and verified in $W"
