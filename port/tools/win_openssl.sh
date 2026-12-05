#!/usr/bin/env bash
# A static OpenSSL for the zig Windows builds (cross-win64.cmake,
# cross-win32.cmake), which PORT_NETPLAY=FETCH's libdatachannel links
# (docs/PORT.md, "Windows"; docs/NETPLAY.md, "WebRTC on Windows"):
#   port/tools/win_openssl.sh x86_64 [PREFIX]   # default ~/.cache/fuse64/openssl-win64
#   port/tools/win_openssl.sh x86 [PREFIX]      # default ~/.cache/fuse64/openssl-win32
# then configure the port with -DPORT_NETPLAY=FETCH -DOPENSSL_ROOT_DIR=PREFIX
# -DOPENSSL_USE_STATIC_LIBS=TRUE.  The tarball is checked against its
# sha256; the build is OpenSSL's mingw64/mingw target with zig cc (no
# assembly, no shared libraries, no tests), installed into PREFIX.
set -euo pipefail
VER=3.5.4
SHA256=967311f84955316969bdb1d8d4b983718ef42338639c621ec4c34fddef355e99
arch=${1:?"usage: $0 x86_64|x86 [PREFIX]"}
case $arch in
    x86_64) target=mingw64; zt=x86_64-windows-gnu; def=openssl-win64 ;;
    x86) target=mingw; zt=x86-windows-gnu; def=openssl-win32 ;;
    *) echo "$0: x86_64 or x86" >&2; exit 2 ;;
esac
cache=${XDG_CACHE_HOME:-$HOME/.cache}/fuse64
prefix=${2:-$cache/$def}
zig=${ZIG:-$(command -v zig || echo "$HOME/.local/opt/zig/zig")}
mkdir -p "$cache"
tgz=$cache/openssl-$VER.tar.gz
if ! echo "$SHA256  $tgz" | sha256sum -c --status 2>/dev/null; then
    curl -sSL -o "$tgz.tmp" "https://github.com/openssl/openssl/releases/download/openssl-$VER/openssl-$VER.tar.gz"
    echo "$SHA256  $tgz.tmp" | sha256sum -c --status || { echo "$0: the tarball's sha256 differs" >&2; exit 1; }
    mv "$tgz.tmp" "$tgz"
fi
work=$(mktemp -d "$cache/openssl-build.XXXXXX")
trap 'rm -rf "$work"' EXIT
tar -xzf "$tgz" -C "$work"
cd "$work/openssl-$VER"
# (zig's own cache in the build directory: its global one may be read-only
# in a sandbox)
export ZIG_GLOBAL_CACHE_DIR=$work/zig-cache ZIG_LOCAL_CACHE_DIR=$work/zig-cache
CC="$zig cc -target $zt" AR="$zig ar" RANLIB="$zig ranlib" RC="$zig rc" \
    perl Configure "$target" no-shared no-asm no-tests no-docs no-apps no-module \
    --prefix="$prefix" --libdir=lib >/dev/null
make -j"$(nproc)" build_libs >/dev/null
make install_dev >/dev/null
echo "$prefix"
