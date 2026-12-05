# Firmware ciné pour Canon EOS M (firmware Canon 2.0.2)

Firmware dédié à la vidéo RAW 10 bits, 2.5K (2520 x 1080) en 1:1, avec une interface minimale.
Base : Magic Lantern (branche crop_rec_4k_mlv_snd / crop_mood), fortement réduite.

État au 5 décembre 2026, branche `noyau`.

## Principe (« hybride »)

- Canon démarre normalement : noyau, pilotes, capteur, aperçu (LiveView).
- Dès que l'aperçu tourne en mode vidéo, l'interface de Canon est coupée : sa tâche
  d'interface ne reçoit plus aucun événement (`hybrid_cut`, dans `src/gui.c`). Elle ne
  dessine plus et ne réagit plus. Seules exceptions : allumer et éteindre l'écran.
- Les touches sont lues à la source, sur le lien avec le microcontrôleur des boutons (MPU),
  par un crochet sur la fonction de réception de Canon (`mpu_key_cbr`, dans `src/cine.c`).
- De Magic Lantern, il reste le chargeur de démarrage et quatre briques utilisées comme
  bibliothèque : `crop_rec` (mode capteur), `mlv_lite` + `raw` (enregistrement), `sd_uhs`
  (vitesse de la carte), plus les utilitaires (dessin, polices, propriétés, réglages).
  Son menu, sa console et ses tâches de fond ne sont plus lancés.

## Commandes

| Touche | Action |
|---|---|
| Molette | Vitesse d'obturation |
| HAUT / BAS | ISO |
| SET / GAUCHE | Balance des blancs + / - |
| DROITE | Bascule de la molette vitesse / ouverture (bandeau jaune) |
| INFO | Loupe de mise au point (x2), INFO pour revenir |
| MENU | Notre menu |
| RECORD | Démarrer / arrêter la prise |

Pendant la prise : écran noir, compteur, nom du fichier ; seul RECORD agit.
Après l'arrêt : rappel du nom du fichier et de la durée pendant 6 secondes.
Sélecteur de mode hors vidéo : l'interface Canon est rebranchée et un avis s'affiche ;
de retour sur vidéo, elle est recoupée.

## Menu

Résolution, Focus peaking, Peaking couleur, Peaking quantité, Zébras surexpo. (mesurés
sur le RAW), Overclock SD, Veille écran, Date et heure.

## Compiler

Chaîne : `arm-none-eabi-gcc`.

```
cd platform/EOSM.202
make SHELL=/bin/bash INSTALL_ALL_SCRIPTS=true autoexec.bin
```

Après un `make clean`, recréer `version.bin` à la main avant de compiler.
Réglages de compilation : `Makefile.user` (`-DCINE_HYBRID`, modules statiques, pas de TCC).
Ajouter `-DCINE_DIAG` à `CFLAG_USER` réactive la boîte noire du démarrage (voir plus bas).

## Installer

Copier `platform/EOSM.202/autoexec.bin` à la racine de la carte SD (carte déjà rendue
amorçable par l'installation de Magic Lantern). Le dossier `ML/` de la carte (polices,
réglages) doit rester en place.

## Fichiers principaux

| Fichier | Rôle |
|---|---|
| `src/cine.c` | Toute notre interface : touches, barres, menu, logo, loupe, veille, date |
| `src/cine_logo.h` | Logo de démarrage |
| `src/hybrid.c`, `src/gui.c` | Coupure de l'interface Canon |
| `src/boot-hack.c` | Démarrage : logo précoce, création des tâches, tâches ML non lancées |
| `src/zebra.c`, `src/raw.c` | Peaking, zébras, correspondance écran / tampon RAW |
| `modules/mlv_lite/mlv_lite.c` | Enregistrement ; `cine_raw_rec_toggle()` |
| `docs/mpu-notes.md` | Protocole du MPU : messages, codes des boutons |
| `src/baremetal.c`, `src/canon_pre_mpu.c` | Essais sans Canon du tout (en pause) |

## Ce qu'on a appris sur l'appareil

- **Limite de 68 tâches.** Canon en a 55 en service au démarrage en mode photo. Avec celles
  de Magic Lantern, la limite est atteinte un instant et une création est refusée (code 5).
  C'était la cause des démarrages ratés. Correctifs : 9 tâches ML ne sont plus créées, et une
  création refusée est retentée (`src/boot-hack.c`).
- **Mode vidéo.** Sur l'EOS M, le sélecteur se lit dans `lv_movie_select` : 2 = vidéo, 1 = photo.
- **Dessin ML avec l'interface Canon coupée.** `liveview_display_idle()` échouait toujours :
  le dialogue courant n'est plus celui de l'aperçu. C'est `cine_overlay_state()` qui répond.
- **Cadrage.** Dans ce mode capteur, l'aperçu temps réel de Canon montre tout le cadre
  enregistré. La fenêtre x5 que suppose Magic Lantern (1032 x 687) est fausse ici ; les
  zébras RAW utilisent la zone utile complète.
- **Écran.** `TurnOnDisplay` / `TurnOffDisplay` ne fonctionnent que depuis la tâche
  d'interface de Canon : passer par `display_on()` / `display_off()`.
- **Horloge.** Écriture par la fonction ROM `0xFF132164` (prend une `struct tm`), celle
  qu'utilise le menu de date de Canon ; lecture par `LoadCalendarFromRTC`.
- Ne pas écrire un même fichier depuis deux tâches : doublons d'entrées sur la carte.

## Boîte noire

Avec `-DCINE_DIAG`, les étapes du démarrage sont notées en mémoire puis écrites dans
`ML/LOGS/BOOTK.LOG` (15 s) et `BOOTC.LOG` (20 s), avec l'état des conditions de dessin et la
géométrie du tampon RAW. `VEILLE.LOG` est écrit 20 s après une mise en veille de l'écran.
