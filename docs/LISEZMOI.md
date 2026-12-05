# cinem : firmware ciné pour Canon EOS M (firmware Canon 2.0.2)

Firmware dédié à la vidéo RAW 10 bits, 2.5K (2520 x 1080) en 1:1, avec une interface minimale.
Base : Magic Lantern (branche crop_rec_4k_mlv_snd / crop_mood), fortement réduite.

État au 5 décembre 2026. Projet non officiel et expérimental, sans lien avec Canon ni avec
le projet Magic Lantern. Licence GPL v2 ou ultérieure, comme Magic Lantern (voir `COPYING`).
Fonctionne uniquement sur l'EOS M en firmware 2.0.2.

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
| Dans la loupe : HAUT / BAS | Déplace le point rapidement : 50 pas fins enchaînés (objectif autofocus, commutateur sur AF) |
| Dans la loupe : SET / GAUCHE | Déplace le point d'un seul pas fin |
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

`make clean` supprime aussi des fichiers suivis par git (bibliothèques, `version.bin`). Les
restaurer ensuite : `git checkout -- platform/EOSM.202`.
Réglages de compilation : `Makefile.user` (`-DCINE_HYBRID`, modules statiques, pas de TCC).
Ajouter `-DCINE_DIAG` à `CFLAG_USER` réactive la boîte noire du démarrage (voir plus bas).

## Installer

Le plus simple, sur macOS ou Linux : brancher la carte SD (formatée dans l'appareil, nommée
`EOS_DIGITAL`), puis une seule commande :

```
curl -fsSL https://raw.githubusercontent.com/dumanhaydar/cinem/main/get.sh | bash
```

Elle télécharge la dernière version publiée, vérifie son empreinte SHA-256, montre la carte
trouvée et demande confirmation avant d'écrire. Pour lire le script avant : `get.sh` à la
racine du dépôt.

### Carte avec un autre nom, et options

Si la carte ne s'appelle pas `EOS_DIGITAL`, ajouter `-s --` après `bash`, puis le chemin du
volume. Le `-s --` indique à bash que la suite est destinée au script :

```
curl -fsSL https://raw.githubusercontent.com/dumanhaydar/cinem/main/get.sh | bash -s -- /Volumes/MA_CARTE
```

Avec des espaces dans le nom, mettre des guillemets : `bash -s -- "/Volumes/Ma Carte"`.
Pour connaître le nom exact du volume : `ls /Volumes` (macOS), `lsblk -o NAME,LABEL,MOUNTPOINT`
(Linux).

Les options se placent au même endroit et se combinent :

| Option | Effet |
|---|---|
| `/Volumes/XXX` | utiliser ce volume au lieu de chercher `EOS_DIGITAL` |
| `--yes` | ne pas demander de confirmation |
| `--no-eject` | ne pas éjecter la carte à la fin |
| `--force` | accepter un volume de plus de 256 Go |

Exemple : `curl -fsSL https://raw.githubusercontent.com/dumanhaydar/cinem/main/get.sh | bash -s -- /Volumes/MA_CARTE --no-eject`

Une version précise plutôt que la dernière : `... | CINEM_VERSION=v2026.12.05 bash`
(nécessite une Release GitHub portant ce nom).

Avec un chemin donné à la main, le script ne vérifie plus le nom du volume : il contrôle
seulement que le dossier est accessible en écriture et fait moins de 256 Go, puis affiche le
chemin et la taille et demande confirmation. C'est le moment de relire ce qu'il affiche.

Une carte au nom différent a en général été formatée sur l'ordinateur. L'installation
fonctionne, mais l'appareil préfère une carte formatée par lui : formatée dans le boîtier,
elle s'appelle `EOS_DIGITAL` et la commande courte suffit.

### Installation à la main

Télécharger `cinem.zip` (branche `release` du dépôt, ou créée par `tools/make_release.sh`),
la décompresser, puis :

| Système | Commande |
|---|---|
| macOS | double-clic sur `install.command`, ou `./install.sh` dans un terminal |
| Linux | `./install.sh` |
| Windows | `powershell -ExecutionPolicy Bypass -File install.ps1` (pas encore testé) |

Le script sauvegarde l'ancien `autoexec.bin` dans `CINEM_BACKUP/`, copie le firmware et les
polices, vérifie la copie et éjecte la carte. Il ne formate rien et ne touche ni aux vidéos
ni aux réglages. Mêmes options que ci-dessus : `./install.sh /chemin/de/la/carte --no-eject`.

### Comment le script choisit la carte

- Avec un chemin (`./install.sh /Volumes/MA_CARTE`) : il prend celui-là.
- Sans chemin : il cherche un volume monté dont le nom commence par `EOS_DIGITAL`, le nom que
  l'appareil donne à la carte au formatage. Il regarde dans `/Volumes` (macOS), puis
  `/media/<utilisateur>`, `/run/media/<utilisateur>`, `/media` et `/mnt` (Linux). Sous Windows,
  il se base sur l'étiquette du volume.
- Une seule carte trouvée : il la propose. Aucune : il s'arrête. Plusieurs : il les liste et
  s'arrête, il faut en désigner une.
- Avant d'écrire, il affiche la carte et sa taille et demande confirmation (`--yes` pour
  sauter la question).

Garde-fous : il refuse `/`, le dossier personnel, et tout volume de plus de 256 Go (sauf
`--force`). Il n'efface et ne formate jamais rien : il écrit `autoexec.bin`, les polices dans
`ML/fonts/`, et `ML-SETUP.FIR` s'il est absent.

Limites : une carte renommée ou formatée sur l'ordinateur n'est pas trouvée, il faut donner
son chemin. Le script reconnaît la carte à son nom et à sa taille, pas à son type : un autre
disque nommé `EOS_DIGITAL` de moins de 256 Go serait proposé. D'où la confirmation.

Sur macOS, si le double-clic est refusé (fichier téléchargé) : clic droit > Ouvrir.

**Première fois sur un appareil ou une carte :** sélecteur sur photo, lancer une fois
« Mise à jour du firmware » dans le menu Canon. Cela exécute l'installateur de Magic Lantern
(`ML-SETUP.FIR`), qui rend l'appareil et la carte amorçables. Puis sélecteur sur vidéo.

Pour revenir à l'appareil d'origine : supprimer `autoexec.bin` de la carte, ou formater la
carte dans l'appareil.

À la main : copier `platform/EOSM.202/autoexec.bin` à la racine de la carte et
`data/fonts/*.rbf` dans `ML/fonts/`.

## Autres appareils

Non pris en charge. La base Magic Lantern est portable, mais pas nos ajouts : le crochet sur
les touches, les adresses dans la mémoire de Canon, les codes des boutons, la fonction
d'écriture de l'horloge et le mode capteur sont propres à l'EOS M 2.0.2. Un portage vers un
modèle proche (650D, 700D, 100D, EOS M2) est envisageable, à condition de retrouver et de
tester chaque adresse sur le boîtier réel.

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
| `get.sh`, `tools/` | Installation en une commande, scripts d'installation, assemblage de l'archive |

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
- **Extinction.** Interface Canon coupée et objectif autofocus monté, l'appareil ne
  s'éteignait plus : le MPU répétait « interrupteur sur OFF » sans fin, LED clignotante.
  Canon a besoin de son interface pour fermer l'aperçu. Elle est rebranchée dès le message
  d'extinction (`06 05 06 11 00`), et nos tâches ne touchent plus à rien.
- **Clignotement de l'interface Canon.** Le `redraw()` de Magic Lantern rend l'écran à Canon
  et lui fait redessiner son dialogue. Interface coupée, cette demande doit rester chez nous :
  la coupure ne laisse passer que « allumer / éteindre l'écran », et un redessin demandé par ML
  efface et refait nos barres (`cine_redraw_request()`). Le défaut était apparu en ouvrant la
  coupure à toutes les demandes internes de ML ; il se voyait surtout avec un objectif
  autofocus et les zébras actifs.
- **Affichage de Canon** (structure à `0x58F14`, code vers `FF4E4000`). Le drapeau `+0x2C`
  utilisé par ML bloque le rafraîchissement partiel (`FF4E634C`). Le rafraîchissement complet
  (`FF4E4338`) l'ignore, mais il ne sert qu'aux changements d'orientation de l'écran et à
  l'extinction : mesuré, zéro appel en fonctionnement normal.
- **Objectif autofocus.** Tous les premiers essais ont été faits avec un objectif manuel. Un
  objectif motorisé change le comportement à l'extinction et multiplie les messages du MPU :
  à tester systématiquement.
- **Mise au point motorisée.** `lens_focus()` fonctionne en vue agrandie. L'autofocus continu
  de Canon est coupé par `PROP_MOVIE_SERVO_AF` si nécessaire. Sur l'objectif d'essai, les trois
  tailles de pas de Canon (1, 2, 3) donnent le même déplacement : le déplacement rapide se fait
  donc par 50 pas fins envoyés sans attendre la confirmation (10 ms d'écart). Magic Lantern
  plafonne les ordres en attente, le nombre de pas réels est donc inférieur et variable.
- **Écran.** `TurnOnDisplay` / `TurnOffDisplay` ne fonctionnent que depuis la tâche
  d'interface de Canon : passer par `display_on()` / `display_off()`.
- **Horloge.** Écriture par la fonction ROM `0xFF132164` (prend une `struct tm`), celle
  qu'utilise le menu de date de Canon ; lecture par `LoadCalendarFromRTC`.
- Ne pas écrire un même fichier depuis deux tâches : doublons d'entrées sur la carte.

## Boîte noire

Avec `-DCINE_DIAG`, les étapes du démarrage sont notées en mémoire puis écrites dans
`ML/LOGS/BOOTK.LOG` (15 s) et `BOOTC.LOG` (20 s), avec l'état des conditions de dessin et la
géométrie du tampon RAW. `VEILLE.LOG` est écrit 20 s après une mise en veille de l'écran.
