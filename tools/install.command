#!/usr/bin/env bash
# macOS : double-clic dans le Finder pour installer cinem sur la carte SD.
cd "$(dirname "$0")" || exit 1
./install.sh "$@"
status=$?
echo
read -r -p "Appuie sur Entree pour fermer cette fenetre. " _
exit $status
