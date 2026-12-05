#!/usr/bin/env bash
# Assemble l'archive a distribuer : dist/cinem-<version>.zip
#
#   tools/make_release.sh [version]     (version par defaut : la date du jour)
#
# L'archive contient le firmware compile, les polices, l'installateur de
# Magic Lantern (ML-SETUP.FIR, pour rendre carte et appareil amorcables) et les
# scripts d'installation. Compiler d'abord : voir docs/LISEZMOI.md.

set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
VERSION="${1:-$(date +%Y-%m-%d)}"
BIN="$ROOT/platform/EOSM.202/autoexec.bin"
[ -f "$BIN" ] || { echo "ERREUR : $BIN absent. Compile d'abord." >&2; exit 1; }

NAME="cinem-$VERSION"
OUT="$ROOT/dist/$NAME"
rm -rf "$OUT"
mkdir -p "$OUT/ML/fonts"

cp "$BIN" "$OUT/autoexec.bin"
cp "$ROOT"/data/fonts/*.rbf "$OUT/ML/fonts/"
cp "$ROOT/platform/EOSM.202/ML-SETUP.FIR" "$OUT/ML-SETUP.FIR"
cp "$ROOT/tools/install.sh" "$ROOT/tools/install.command" "$ROOT/tools/install.ps1" "$OUT/"
cp "$ROOT/docs/LISEZMOI.md" "$ROOT/COPYING" "$OUT/"
chmod +x "$OUT/install.sh" "$OUT/install.command"

( cd "$ROOT/dist" && rm -f "$NAME.zip" && zip -q -r "$NAME.zip" "$NAME" )
# nom fixe pour le telechargement direct (get.sh) : a joindre a la Release avec son empreinte
cp "$ROOT/dist/$NAME.zip" "$ROOT/dist/cinem.zip"
if command -v sha256sum >/dev/null 2>&1; then ( cd "$ROOT/dist" && sha256sum cinem.zip > cinem.zip.sha256 )
else ( cd "$ROOT/dist" && shasum -a 256 cinem.zip > cinem.zip.sha256 ); fi
if command -v md5sum >/dev/null 2>&1; then sum="$(md5sum "$BIN" | cut -d' ' -f1)"; else sum="$(md5 -q "$BIN")"; fi
echo "dist/$NAME.zip  (autoexec.bin : $sum)"
echo "A joindre a la Release GitHub : dist/cinem.zip et dist/cinem.zip.sha256"
