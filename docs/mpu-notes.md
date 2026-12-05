# MPU de l'EOS M (2.0.2) : notes d'analyse

## Couche liaison (code Canon copié en RAM, ROM 0xFFA6AE90 -> RAM 0x1900)

- Init 0x1DC54 (appelée par InitializeIntercom FF0C3B90). Arguments : REQ, n° d'IRQ, CTL, callback.
  Callback de réception = RAM 0x36A0.
- ISR MREQ 0x1DB38 : CTL = 0x1C ; si CTL bit0 -> sortie. Si REQ bit1 = 1 (le MPU parle) : TX 0, départ.
- ISR SIO3 0x1DBBC : lit RX, appelle 0x1DE6C (assemblage du message), relance tant que le message n'est pas complet.
- 0x1DE6C : message complet quand nb d'octets reçus = 1er octet ; appelle le callback avec msg+1.
- Aucune réponse au MPU au niveau liaison.

## Répartition (RAM 0x36A0), selon la classe (3e octet du message)

| classe | destination |
|---|---|
| 05 | handler [ctx+8] (événements de mesure : 06 04 05 00 = SW1 on, 05 0B = SW1 off) |
| 06 | handler [ctx+4](id, valeur) = boutons ; installé par PROP_PERMIT_ICU_EVENT (ROM FF0CD3D4 -> FF0CCBD8) |
| 07, 08, 0A, 0B, 0D | handlers dédiés |
| autres (01-04, 09) | propriétés (PropMgr) |

## Boutons (FF0CCBD8 -> bindReceiveSwitch FF0CC564)

- id 0x11 (allumage), 0x12 (trappe carte), 0x13 (trappe batterie) : traités tout de suite.
- autres : mis en file (30 max) jusqu'à ce que le GUI soit prêt, puis GUI_Control (FF0D7674).
- Canon ne renvoie rien au MPU après un bouton.

## Allumage

- Batterie insérée : démarrage de contrôle, 06 05 06 11 00 00, puis PROP_TERMINATE_SHUT_REQ (02 0B 00).
  Confirmer (02 0B 02) fait considérer l'appareil comme éteint : le bouton ON est alors ignoré.
- Bouton ON : 06 05 06 11 01 00.
- PROP_ICU_AUTO_POWEROFF (03 11) : 1 = autorisée, 2 = interdite, 3 = prolonger.

## Codes boutons vus sur l'appareil (06 05 06 id val 00)

HAUT 18, BAS 19, GAUCHE 1B, DROITE 1C, SET 0C, MENU 00, INFO 01, LECTURE 03,
sélecteur de mode 22 (01 vidéo, 00 photo), trappe carte 12, allumage 11, état 26.
Molette : pas de message bouton, le MPU envoie directement PROP_SHUTTER (06 05 01 05 vv 00).

## Bug corrigé (2w)

Mon gestionnaire d'interruptions arrêtait de réactiver MREQ après 2000 interruptions
(garde-fou anti-tempête). Avec la boucle 12/26 du démarrage, la limite était atteinte
avant les premiers appuis : le MPU semblait « n'envoyer qu'une touche ».

## Journal réel avec Canon (mpuspy, 27/11)

- En LiveView, Canon envoie en boucle des messages de classe 09 (04 09 00, 07 09 04, 08 09 1A,
  11 09 0A, 23 09 17) et 03 3B ; le MPU répond (classe 09). Le MPU s'en sert sans doute pour la mesure.
- Chaque touche est précédée de 06 05 06 26 01 00 (« une touche arrive »).
- MENU = 06 05 06 00 01. À l'ouverture du menu, Canon envoie PROP_ICU_UILOCK = 7F (05 04 01 7F),
  à la fermeture 05 04 01 00 ; le MPU fait l'écho.
- Q/SET = 20 01 puis 0C 00. RECORD = 21 01 ; Canon passe alors l'extinction auto à 2 (03 11 02),
  puis la remet à 1.
- ✱ (flèche gauche) en LiveView : pas de code 1B, mais début de mesure 06 04 05 00, fin 06 04 05 0B.
- Molette : 06 05 01 05 vv ; Canon renvoie parfois la valeur (05 01 05 vv).
- 06 05 06 11 00 = interrupteur sur OFF (et non « démarrage de contrôle »).
- **Complete WaitID** : quand le dernier octet utile d'un message du MPU vaut 01, Canon répond
  08 06 00 00 <classe> <id> 00 (vu pour 04 0C, 01 07, 01 55, 01 70).
