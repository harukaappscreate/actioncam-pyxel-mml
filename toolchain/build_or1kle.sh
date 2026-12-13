#!/bin/sh
set -eu
SCRIPT_DIR=$(cd "$(dirname "$0")" && pwd)
S="$SCRIPT_DIR/src"
P="$SCRIPT_DIR/or1kle"
J=$(sysctl -n hw.ncpu)
export MAKEINFO=true

edit() {
  grep -qF -- "$2" "$1" || { echo "patch: expected text not found in $1: $2" >&2; exit 1; }
  python3 -I -c 'import sys; p,o,n=sys.argv[1:4]; s=open(p).read(); open(p,"w").write(s.replace(o,n,1))' "$1" "$2" "$3"
}

if [ ! -f "$S/.patched" ]; then
  B="$S/binutils-2.43.1"
  edit "$B/bfd/elf32-or1k.c" '#define TARGET_BIG_SYM			or1k_elf32_vec' '#define TARGET_LITTLE_SYM		or1k_elf32_vec'
  edit "$B/bfd/elf32-or1k.c" '#define TARGET_BIG_NAME			"elf32-or1k"' '#define TARGET_LITTLE_NAME		"elf32-or1k"'
  edit "$B/gas/config/tc-or1k.h" '#define TARGET_BYTES_BIG_ENDIAN 1' '#define TARGET_BYTES_BIG_ENDIAN 0'
  edit "$B/gas/config/tc-or1k.c" 'CGEN_ENDIAN_BIG,' 'CGEN_ENDIAN_LITTLE,'
  edit "$B/gas/config/tc-or1k.c" 'number_to_chars_bigendian (buf, val, n);' 'number_to_chars_littleendian (buf, val, n);'

  G="$S/gcc-14.2.0/gcc/config/or1k"
  edit "$G/or1k.h" '#define BYTES_BIG_ENDIAN 1' '#define BYTES_BIG_ENDIAN 0'
  edit "$G/or1k.h" '#define WORDS_BIG_ENDIAN 1' '#define WORDS_BIG_ENDIAN 0'
  edit "$G/or1k.md" '(define_delay (eq_attr "type" "control")
  [(eq_attr "type" "alu,st,ld") (nil) (nil)])' '; AX3295B: no branch delay slots.'
  edit "$G/or1k.cc" '	fputs ("\n\t l.nop\n", file);' '	; /* AX3295B: no delay slots.  */'
  touch "$S/.patched"
  echo "Sources patched for little-endian no-delay-slot OR1K"
fi

mkdir -p "$S/build-binutils" "$S/build-gcc" "$P"

if [ ! -x "$P/bin/or1kle-elf-as" ]; then
  rm -rf "$S/build-binutils"/*
  cd "$S/build-binutils"
  ../binutils-2.43.1/configure \
    --target=or1k-elf \
    --program-prefix=or1kle-elf- \
    --prefix="$P" \
    --with-system-zlib \
    --disable-nls \
    --disable-werror \
    --disable-gdb \
    --disable-gdbserver \
    --disable-sim \
    --disable-gprofng \
    --disable-libctf \
    CFLAGS="-O2" CXXFLAGS="-O2"
  make -j"$J" MAKEINFO=true
  make install MAKEINFO=true
fi

if [ ! -x "$P/bin/or1kle-elf-gcc" ]; then
  rm -rf "$S/build-gcc"/*
  cd "$S/build-gcc"
  PATH="$P/bin:$PATH" ../gcc-14.2.0/configure \
    --target=or1k-elf \
    --program-prefix=or1kle-elf- \
    --prefix="$P" \
    --with-system-zlib \
    --disable-nls \
    --disable-werror \
    --enable-languages=c \
    --without-headers \
    --with-newlib \
    --disable-shared \
    --disable-threads \
    --disable-libssp \
    --disable-libquadmath \
    --disable-libgomp \
    --disable-libatomic \
    --disable-multilib \
    AS_FOR_TARGET="$P/bin/or1kle-elf-as" \
    LD_FOR_TARGET="$P/bin/or1kle-elf-ld" \
    AR_FOR_TARGET="$P/bin/or1kle-elf-ar" \
    RANLIB_FOR_TARGET="$P/bin/or1kle-elf-ranlib" \
    CFLAGS="-O2" CXXFLAGS="-O2"
  PATH="$P/bin:$PATH" make -j"$J" MAKEINFO=true all-gcc all-target-libgcc
  PATH="$P/bin:$PATH" make MAKEINFO=true install-gcc install-target-libgcc
fi

ln -sf ../../../../or1k-elf/bin/ld "$P/libexec/gcc/or1k-elf/14.2.0/real-ld"
echo "or1kle-elf toolchain ready in $P"
