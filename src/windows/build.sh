#!/bin/bash
# build.sh: builds the Windows panel and the ASIO part (64 and 32 bits) on a PC with Visual Studio and brings them to src/build/windows/.   usage: WINDOWS_PC=name src/windows/build.sh      name: the PC, as in the SSH settings
set -euo pipefail
cd "$(dirname "$0")"; OUT=../build/windows; mkdir -p "$OUT"/{x64,x86}; PC=${WINDOWS_PC:?name of the PC}; D='oa-ft-mausb'; pc() { ssh "$PC" "$@"; }
pc "if not exist $D\\panel mkdir $D\\panel & if not exist $D\\asio mkdir $D\\asio"; scp -q panel/* "$PC:$D/panel/"; scp -q asio/* "$PC:$D/asio/"
pc "$D\\panel\\build.cmd" & A=$!; pc "$D\\asio\\build.cmd x64" & B=$!; pc "$D\\asio\\build.cmd x86" & C=$!; wait $A; wait $B; wait $C
scp -q "$PC:$D/panel/OA FT MAUSB.exe" "$OUT/"; for a in x64 x86; do scp -q "$PC:$D/asio/out-$a/OA FT MAUSB ASIO.dll" "$OUT/$a/"; done; ls -la "$OUT" "$OUT"/x*
