#!/bin/bash
# build-installer.sh: builds the Windows installer on a PC and brings it to src/build/windows/.
# usage: WINDOWS_PC=name src/windows/build-installer.sh FOLDER      FOLDER: M-Audio's 6.1.11 unpacked (msi1/files, redist). Every file taken from it must have the hash in installer/maudio-6.1.11.sha256.
# Needs what src/windows/build.sh puts in src/build/windows and Inno Setup 6 in oa-ft-mausb\inno on the PC.
set -euo pipefail
FROM=$(cd "${1:?folder of the unpacked 6.1.11}" && pwd); cd "$(dirname "$0")"; PC=${WINDOWS_PC:?name of the PC}; OUT=../build/windows; I=installer; V=$(sed -n 's/.*VERSION_TEXT L"\(.*\)"/\1/p' panel/version.h); T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
mkdir -p "$T"/{panel,x64,x86,driver,redist,licenses}
while read -r hash from to; do cp "$FROM/$from" "$T/$to"; [ "$(shasum -a 256 "$T/$to" | cut -d' ' -f1)" = "$hash" ] || { echo "not M-Audio's file: $from"; exit 1; }; done < $I/maudio-6.1.11.sha256
cp "$OUT/OA FT MAUSB.exe" panel/panel.ico "$T/panel/"; for a in x64 x86; do cp "$OUT/$a/OA FT MAUSB ASIO.dll" "$T/$a/"; done; cp panel/icon.png "$T/small.png"; cp $I/ft-mausb.iss "$T/"
for f in "../../LICENSE LICENSE.txt" "$I/NOTICE.txt NOTICE.txt" "panel/Inter-LICENSE.txt Inter-LICENSE.txt"; do set -- $f; sed $'s/\r$//; s/$/\r/' "$1" > "$T/licenses/$2"; done
cat > "$T/build.cmd" <<'C'
@echo off
cd /d "%~dp0"
powershell -NoProfile -Command "$c=(Get-AuthenticodeSignature driver\MAudioFastTrackPro.cat).SignerCertificate; if($c.Thumbprint -ne '43CD22ED7C6406A33B3BD1C98818EB365733BF6F'){ exit 1 }; [IO.File]::WriteAllBytes((Join-Path (Get-Location) 'avid.cer'),$c.RawData)" || exit /b 1
..\inno\ISCC.exe /Qp /DVersion=%1 ft-mausb.iss
C
ssh "$PC" 'if exist oa-ft-mausb\setup rmdir /s /q oa-ft-mausb\setup'; scp -qr "$T" "$PC:oa-ft-mausb/setup"
ssh "$PC" "oa-ft-mausb\\setup\\build.cmd $V"; scp -q "$PC:oa-ft-mausb/setup/out/OA-FT-MAUSB-$V.exe" "$OUT/"; ls -la "$OUT"; shasum -a 256 "$OUT/OA-FT-MAUSB-$V.exe"
