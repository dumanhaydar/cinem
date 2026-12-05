/* hybrid.c : firmware hybride.
 *
 * Canon demarre normalement et lance l'apercu. Ensuite on coupe son interface :
 * elle ne recoit plus aucun evenement (voir gui.c, hybrid_cut), donc elle ne
 * dessine plus rien et ne reagit plus a rien. L'apercu, lui, continue dans
 * d'autres taches. Notre code (cine.c) lit les touches a la source (MPU),
 * dessine seul a l'ecran et lance lui-meme l'enregistrement.
 *
 * Essais precedents :
 *  - interface bloquee des le demarrage : Canon n'initialise jamais l'ecran,
 *    tout reste bloque (ecran noir) ;
 *  - interface coupee sans verrou du declencheur : une photo part et l'appareil
 *    se fige, car plus personne ne termine la prise de vue.
 */
#include "dryos.h"
#include "bmp.h"
#include "property.h"
#include "propvalues.h"

volatile int hybrid_cut = 0;    /* 1 : l'interface Canon est coupee (voir gui.c) */

/* la coupure est faite au debut de cine_task (cine.c) : pas de tache en plus,
 * une tache supplementaire avait deja empeche une autre de demarrer. */
