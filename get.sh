#!/usr/bin/env bash
# cinem : telecharge la derniere version publiee et l'installe sur la carte SD.
#
#   curl -fsSL https://raw.githubusercontent.com/dumanhaydar/cinem/main/get.sh | bash
#
# Avec des options pour l'installateur (voir tools/install.sh) :
#
#   curl -fsSL https://raw.githubusercontent.com/dumanhaydar/cinem/main/get.sh | bash -s -- /Volumes/MA_CARTE
#
# Une version precise : CINEM_VERSION=v2026.12.05 devant "bash".
#
# Le script telecharge cinem.zip depuis les Releases GitHub (a defaut, depuis la
# branche "release" du depot), verifie son
# empreinte, le decompresse dans un dossier temporaire et lance install.sh,
# qui montre la carte trouvee et demande confirmation avant d'ecrire.

set -euo pipefail

REPO="dumanhaydar/cinem"
VERSION="${CINEM_VERSION:-latest}"
if [ "$VERSION" = "latest" ]; then
    BASE="https://github.com/$REPO/releases/latest/download"
else
    BASE="https://github.com/$REPO/releases/download/$VERSION"
fi
BASE="${CINEM_BASE_URL:-$BASE}"      # pour les essais

fail() { printf 'ERREUR : %s\n' "$*" >&2; exit 1; }
command -v curl  >/dev/null 2>&1 || fail "curl est necessaire."
command -v unzip >/dev/null 2>&1 || fail "unzip est necessaire."

TMP="$(mktemp -d "${TMPDIR:-/tmp}/cinem.XXXXXX")"
trap 'rm -rf "$TMP"' EXIT

echo "Telechargement de cinem ($VERSION)..."
if ! curl -fsSL "$BASE/cinem.zip" -o "$TMP/cinem.zip" 2>/dev/null; then
    # pas de Release GitHub : la meme archive est aussi tenue sur la branche "release"
    [ "$VERSION" = "latest" ] && [ -z "${CINEM_BASE_URL:-}" ] \
        || fail "telechargement impossible : $BASE/cinem.zip (version inconnue, ou pas de reseau)."
    BASE="https://raw.githubusercontent.com/$REPO/release"
    curl -fsSL "$BASE/cinem.zip" -o "$TMP/cinem.zip" \
        || fail "telechargement impossible (aucune version publiee, ou pas de reseau)."
fi
curl -fsSL "$BASE/cinem.zip.sha256" -o "$TMP/cinem.zip.sha256" \
    || fail "empreinte introuvable : $BASE/cinem.zip.sha256"

want="$(cut -d' ' -f1 < "$TMP/cinem.zip.sha256")"
if command -v sha256sum >/dev/null 2>&1; then got="$(sha256sum "$TMP/cinem.zip" | cut -d' ' -f1)"
else got="$(shasum -a 256 "$TMP/cinem.zip" | cut -d' ' -f1)"; fi
[ -n "$want" ] && [ "$want" = "$got" ] || fail "l'archive telechargee est corrompue (empreinte differente). Recommence."

unzip -q "$TMP/cinem.zip" -d "$TMP/x"
installer="$(find "$TMP/x" -maxdepth 2 -name install.sh | head -n 1)"
[ -n "$installer" ] || fail "install.sh absent de l'archive."
chmod +x "$installer"

# lance par "curl | bash", l'entree standard est le script lui-meme :
# la confirmation de l'installateur doit se lire sur le terminal
if [ -r /dev/tty ] && ( : < /dev/tty ) 2>/dev/null; then
    "$installer" "$@" < /dev/tty
else
    "$installer" "$@"
fi
