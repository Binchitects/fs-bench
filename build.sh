#!/usr/bin/env sh
# Builds fsbench on Linux and macOS. Uses CMake when available, otherwise calls the compiler directly.
# Extra compiler and linker flags: CXXFLAGS and LDFLAGS (e.g. LDFLAGS=-static).
set -eu
cd "$(dirname "$0")"
jobs="$(nproc 2>/dev/null || sysctl -n hw.ncpu 2>/dev/null || echo 4)"

if command -v cmake >/dev/null 2>&1; then
    cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
    cmake --build build -j"$jobs"
else
    CXX="${CXX:-g++}"
    if [ "$(uname -s)" = Darwin ]; then
        LDFLAGS="${LDFLAGS:-} -framework IOKit -framework CoreFoundation"
    fi
    obj=build/obj
    mkdir -p "$obj"
    newest_header="$(ls -t src/*.hpp src/*/*.hpp build.sh | head -n 1)"
    # Compile what changed, several files at a time.
    for src in src/*.cpp src/tests/*.cpp src/bench/*.cpp; do
        o="$obj/$(echo "$src" | tr '/' '_').o"
        if [ ! -e "$o" ] || [ "$src" -nt "$o" ] || [ "$newest_header" -nt "$o" ]; then
            printf '%s\n%s\n' "$src" "$o"
        fi
    done | xargs -P "$jobs" -n 2 sh -c \
        '[ $# -eq 0 ] || exec '"$CXX"' -std=c++20 -O2 -Wall -Wextra -pthread -Isrc '"${CXXFLAGS:-}"' -c "$0" -o "$1"'
    # shellcheck disable=SC2086
    "$CXX" -pthread "$obj"/*.o ${LDFLAGS:-} -o build/fsbench
fi
echo "built: build/fsbench"
