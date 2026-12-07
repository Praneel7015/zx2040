#!/usr/bin/env bash
# Builds the release files into $1 (default dist/). Needs PICO_SDK_PATH and
# arm-none-eabi-gcc on the PATH; used by .github/workflows/handheld.yml and
# works the same on a PC.
set -euo pipefail
out=$(realpath -m "${1:-dist}")
b=build-ci
mkdir -p "$out"
gen=(); command -v ninja >/dev/null && gen=(-G Ninja)

cmake -S . -B $b "${gen[@]}" -DPICO_BOARD=pico -DCMAKE_BUILD_TYPE=Release -DHANDHELD=ON
cmake --build $b --target zx_handheld_loader zx_handheld
cp $b/zx_handheld_loader.uf2 "$out/ZX.uf2"            # for the SD boot loader
cp $b/zx_handheld.uf2 "$out/ZX-standalone.uf2"        # flashed on its own
ls -l "$out"
