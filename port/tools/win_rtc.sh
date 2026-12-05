#!/usr/bin/env bash
# The WebRTC transport on Windows, run here (docs/NETPLAY.md, "WebRTC on
# Windows"): zig's Windows builds with libdatachannel (PORT_NETPLAY=FETCH,
# OpenSSL from win_openssl.sh) played under a 64-bit wine from nixpkgs
# (wineWow64Packages.stable through nix-shell: the system's wine is 32-bit
# only; WoW64 runs i386 programs too), against each other and against a
# Linux build, by test.py netplay --rtc.
#   port/tools/win_rtc.sh build          # build-port-win64 and build-port-win32, and build-port (Linux, headless)
#   port/tools/win_rtc.sh test [ARGS]    # test.py netplay build-port-win64 --rtc ... ARGS, in the nix-shell
#   port/tools/win_rtc.sh shell          # that nix-shell (wine on the PATH, WINEPREFIX set)
# WIN_RTC_PEERS (test) names the peers' builds, comma-separated and round
# robin (default build-port-win64,build-port: Windows x64 against Linux);
# the first BUILD runs the loopback checks.  wine runs in a prefix of its
# own (build-port-wine64), with no display.
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
cd "$root"
cache=${XDG_CACHE_HOME:-$HOME/.cache}/fuse64
WINE_PKG=${WINE_PKG:-wineWow64Packages.stable}
export WINEPREFIX=${WINEPREFIX:-$root/build-port-wine64} WINEDEBUG=${WINEDEBUG:--all}
unset DISPLAY WAYLAND_DISPLAY
cmd=${1:-test}
shift || true
case $cmd in
build)
    for a in win64:x86_64 win32:x86; do
        b=${a%%:*} arch=${a##*:}
        [ -f "$cache/openssl-$b/lib/libssl.a" ] || port/tools/win_openssl.sh "$arch" "$cache/openssl-$b"
        cmake -S port -B "build-port-$b" -G Ninja -DCMAKE_TOOLCHAIN_FILE="$root/port/tools/cross-$b.cmake" \
            -DPORT_NETPLAY=FETCH -DOPENSSL_ROOT_DIR="$cache/openssl-$b" -DOPENSSL_USE_STATIC_LIBS=TRUE
        cmake --build "build-port-$b"
    done
    [ -f build-port/CMakeCache.txt ] || cmake -S port -B build-port -G Ninja -DCMAKE_C_COMPILER=clang \
        -DCMAKE_CXX_COMPILER=clang++ -DPORT_SDL=OFF -DPORT_GL=OFF
    cmake --build build-port
    ;;
test)
    peers=${WIN_RTC_PEERS:-build-port-win64,build-port}
    first=${peers%%,*}
    exec nix-shell -p "$WINE_PKG" --run "$(printf '%q ' python3 port/tools/test.py netplay "$first" --rtc "$peers" "$@")"
    ;;
shell)
    exec nix-shell -p "$WINE_PKG"
    ;;
*)
    echo "usage: $0 build | test [test.py ARGS] | shell" >&2
    exit 2
    ;;
esac
