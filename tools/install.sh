#!/usr/bin/env bash
# cinem : installation sur une carte SD (macOS et Linux).
#
#   ./install.sh                 cherche la carte toute seule
#   ./install.sh /Volumes/XXX    carte indiquee a la main
#   ./install.sh --no-eject      ne pas ejecter la carte a la fin
#
# Le script sauvegarde l'ancien autoexec.bin, copie le firmware et les polices,
# verifie la copie, puis ejecte la carte. Il ne formate rien et ne touche pas
# aux videos ni aux reglages deja presents.

set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
EJECT=1
CARD=""

for arg in "$@"; do
    case "$arg" in
        --no-eject) EJECT=0 ;;
        -h|--help)  sed -n '2,11p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
        *)          CARD="$arg" ;;
    esac
done

say()  { printf '%s\n' "$*"; }
fail() { printf 'ERREUR : %s\n' "$*" >&2; exit 1; }

# --- les fichiers a installer : a cote du script, ou un dossier au-dessus ---
SRC=""
for d in "$HERE" "$HERE/.."; do
    if [ -f "$d/autoexec.bin" ] && [ -d "$d/ML/fonts" ]; then SRC="$(cd "$d" && pwd)"; break; fi
done
[ -n "$SRC" ] || fail "autoexec.bin et ML/fonts introuvables a cote de ce script."

# --- la carte ---
is_card() { [ -d "$1" ] && [ -w "$1" ]; }

if [ -z "$CARD" ]; then
    found=()
    for base in /Volumes "/media/${USER:-}" "/run/media/${USER:-}" /media /mnt; do
        [ -d "$base" ] || continue
        for v in "$base"/EOS_DIGITAL*; do
            is_card "$v" && found+=("$v")
        done
    done
    if [ "${#found[@]}" -eq 0 ]; then
        fail "aucune carte EOS_DIGITAL trouvee. Formate la carte dans l'appareil, rebranche-la, ou donne son chemin : ./install.sh /chemin/vers/la/carte"
    elif [ "${#found[@]}" -gt 1 ]; then
        say "Plusieurs cartes trouvees :"; printf '  %s\n' "${found[@]}"
        fail "indique laquelle : ./install.sh /chemin/vers/la/carte"
    fi
    CARD="${found[0]}"
fi

is_card "$CARD" || fail "\"$CARD\" n'est pas un dossier accessible en ecriture."
CARD="${CARD%/}"
case "$CARD" in /|"$HOME") fail "\"$CARD\" n'est pas une carte SD." ;; esac

checksum() {
    if command -v md5sum >/dev/null 2>&1; then md5sum "$1" | cut -d' ' -f1
    else md5 -q "$1"; fi
}

say "Carte    : $CARD"
say "Firmware : $SRC/autoexec.bin ($(checksum "$SRC/autoexec.bin"))"

FIRST=1
[ -f "$CARD/autoexec.bin" ] && FIRST=0

# --- sauvegarde de l'ancien firmware ---
if [ "$FIRST" -eq 0 ]; then
    if [ "$(checksum "$CARD/autoexec.bin")" = "$(checksum "$SRC/autoexec.bin")" ]; then
        say "Cette version est deja sur la carte."
    else
        mkdir -p "$CARD/CINEM_BACKUP"
        bak="$CARD/CINEM_BACKUP/autoexec-$(date +%Y%m%d-%H%M%S).bin"
        cp "$CARD/autoexec.bin" "$bak"
        say "Ancien firmware sauvegarde : ${bak#"$CARD"/}"
    fi
fi

# --- copie ---
mkdir -p "$CARD/ML/fonts" "$CARD/ML/SETTINGS" "$CARD/ML/LOGS"
cp "$SRC"/ML/fonts/*.rbf "$CARD/ML/fonts/"
cp "$SRC/autoexec.bin" "$CARD/autoexec.bin.tmp"
mv -f "$CARD/autoexec.bin.tmp" "$CARD/autoexec.bin"
if [ -f "$SRC/ML-SETUP.FIR" ] && [ ! -f "$CARD/ML-SETUP.FIR" ]; then
    cp "$SRC/ML-SETUP.FIR" "$CARD/ML-SETUP.FIR"
fi
sync

# --- verification ---
[ "$(checksum "$CARD/autoexec.bin")" = "$(checksum "$SRC/autoexec.bin")" ] \
    || fail "la copie ne correspond pas a l'original. Carte non ejectee, recommence."
say "Copie verifiee."

# --- ejection ---
if [ "$EJECT" -eq 1 ]; then
    if command -v diskutil >/dev/null 2>&1; then
        diskutil eject "$CARD" >/dev/null && say "Carte ejectee : tu peux la retirer."
    elif command -v udisksctl >/dev/null 2>&1; then
        dev="$(findmnt -n -o SOURCE --target "$CARD" 2>/dev/null || true)"
        if [ -n "$dev" ] && udisksctl unmount -b "$dev" >/dev/null 2>&1; then
            say "Carte demontee : tu peux la retirer."
        else
            say "Demonte la carte avant de la retirer."
        fi
    else
        say "Demonte la carte avant de la retirer."
    fi
fi

say ""
if [ "$FIRST" -eq 1 ]; then
    say "Premiere installation sur cette carte :"
    say "  1. Appareil en firmware Canon 2.0.2, selecteur sur photo (pas sur A+)."
    say "  2. Menu Canon > onglet cle a molette > Firmware > mettre a jour."
    say "     Cela rend la carte et l'appareil amorcables. A faire une seule fois."
    say "  3. Eteins, mets le selecteur sur video, rallume."
else
    say "Mets la carte dans l'appareil, selecteur sur video, et allume."
fi
