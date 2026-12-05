/* cine.c : interface minimale "cine" pour Canon EOS M (2.0.2)
 *
 * Remplace le menu Magic Lantern par :
 *  - une barre haute  : resolution, cadence, bits, temps restant sur la carte
 *  - une barre basse  : vitesse, ouverture, ISO, balance des blancs
 *                       (gauche/droite choisit, haut/bas ou molette change)
 *  - un menu court sur MENU : resolution, peaking, overclock SD
 *
 * Le menu ML et le menu Canon ne sont plus accessibles.
 * Base : Magic Lantern / crop mood (GPL). Ce fichier est sous GPL.
 */

#include "dryos.h"
#include "bmp.h"
#include "lens.h"
#include "config.h"
#include "property.h"
#include "propvalues.h"
#include "gui-common.h"
#include "fio-ml.h"
#include "fps.h"
#include "zebra.h"
#include "beep.h"
#include "shoot.h"
#include "menu.h"

#include "../platform/EOSM.202/gui.h"
#include "patch.h"
#include "powersave.h"
#include "focus.h"
#include "cine_logo.h"

/* Boite noire du demarrage : jalons notes en memoire (aucune ecriture pendant le
 * demarrage), ecrits plus tard dans ML/LOGS. Elle a servi a trouver la limite de
 * 68 taches et les conditions du dessin ML. Inactive, sauf compilation avec
 * -DCINE_DIAG. */
static volatile int dg_keys = 0, dg_mpu = 0;
#ifdef CINE_DIAG
static struct { int ms; const char * name; int a, b; } bs[48];
static volatile int bs_n = 0;
void cine_stage_val(const char * name, int a, int b)
{
    uint32_t old = cli();
    int i = bs_n; if (i < 48) bs_n = i + 1;
    sei(old);
    if (i >= 48) return;
    bs[i].ms = get_ms_clock(); bs[i].name = name; bs[i].a = a; bs[i].b = b;
}
#else
void cine_stage_val(const char * name, int a, int b) { }
#endif
void cine_stage(const char * name) { cine_stage_val(name, lv, lv_movie_select); }
#ifdef CINE_DIAG
static uint8_t dg_ring[40][8]; static int dg_ring_ms[40]; static volatile int dg_ring_n = 0;
static volatile int dg_off_seen = 0, dg_dump_key_at = 0;
#endif

/* ---------- reglages exposes ---------- */

/* parametre selectionne dans la barre basse */
enum { P_SHUTTER, P_APERTURE, P_ISO, P_WB, P_COUNT };
static volatile int splash_active = 1;   /* logo affiche : rien d'autre ne dessine */
static int sel = -1;
static volatile int info_fake = 0;   /* INFO envoye par nous : a laisser passer */
static int info_tries = 0;   /* plus de selection : chaque reglage a sa commande */

/* objectif manuel (Samyang...) : pas de contacts, l'ouverture se regle sur la bague */
static int lens_is_electronic(void)
{
    return lens_info.name[0] != 0 && lens_info.raw_aperture != 0;
}

static int param_visible(int p)
{
    return p != P_APERTURE || lens_is_electronic();
}

static int next_param(int from, int dir)
{
    int p = from;
    for (int i = 0; i < P_COUNT; i++)
    {
        p = MOD(p + dir, P_COUNT);
        if (param_visible(p)) return p;
    }
    return from;
}

/* menu court */
static int menu_open = 0;
static int menu_sel = 0;
static int last_key = 0, key_count = 0;
static volatile int hook_state = -9;   /* diagnostic : -9 tache pas lancee, -8 attente, sinon retour du crochet */
static volatile int hook_hits = 0;   /* diagnostic : derniere touche recue */
/* diagnostic : tout ce qui entre dans la boucle de Canon, sans filtre */
static int spy_type[4], spy_param[4], spy_n = 0;
void cine_spy_event(struct event * e)
{
    if (e->type == 0 && e->param == GMT_OLC_INFO_CHANGED) return;
    for (int i = 3; i > 0; i--) { spy_type[i] = spy_type[i-1]; spy_param[i] = spy_param[i-1]; }
    spy_type[0] = e->type; spy_param[0] = e->param; spy_n++;
}

/* Veille de l'ecran : 0 = jamais, sinon 1 / 3 / 5 minutes sans touche (hors prise) */
static CONFIG_INT("cine.sleep", cine_sleep, 0);
static volatile int activity_ms = 0;    /* dernier appui (horloge en ms) */
static volatile int dg_fb_lost = 0, dg_redraws = 0;   /* DIAG : drapeau retrouve a zero, redessins demandes par ML */
static volatile int cine_off = 0;       /* interrupteur sur OFF : on rend la main a Canon */
static volatile int screen_off = 0;
static int sleep_dump_at = 0;
void cine_stage_val(const char * name, int a, int b);
void cine_stage_dump(const char * file);     /* ecran eteint par notre veille */

struct cine_item
{
    const char * label;
    const char * cfg;           /* nom de la variable de config ML */
    int count;
    const char * choices[6];
    const char * note;
    int values[6];              /* valeurs reelles si elles ne sont pas 0, 1, 2... (sinon tout a zero) */
};

/* valeurs relevees dans crop_rec.c / sd_uhs.c / zebra.c */
static const struct cine_item items[] = {
    { "Resolution",   "crop.preset_1x1",  4, { "2.5K 2520x1080", "2.8K 2880x1226", "3K 3072x1308", "1440p 2560x1440" }, 0 },
    { "Focus peaking","focus.peaking",    2, { "OFF", "ON" }, 0 },
    { "Peaking couleur",  "focus.peaking.color", 6, { "Rouge", "Vert", "Bleu", "Cyan", "Magenta", "Jaune" }, 0 },
    { "Peaking quantite", "focus.peaking.thr",   4, { "Peu", "Normal", "Beaucoup", "Maximum" }, 0, { 2, 5, 15, 30 } },
    { "Zebras surexpo.",  "zebra.draw",          2, { "OFF", "ON" }, "zones brulees dans le RAW" },
    { "Overclock SD", "sd.sd_overclock",  3, { "OFF", "160 MHz", "192 MHz" }, "redemarrer" },
    { "Veille ecran", "cine.sleep",       4, { "OFF", "1 min", "3 min", "5 min" }, "une touche rallume" },
    { "Date et heure", 0,                 0, { 0 }, "SET pour regler" },
};
#define ITEM_COUNT ((int)(sizeof(items) / sizeof(items[0])))

static int cfg_get(const char * name)
{
    return get_config_var(name);
}

static void cfg_set(const char * name, int value)
{
    set_config_var(name, value);
}

/* ---------- valeurs a afficher ---------- */

static void fmt_shutter(char * buf, int len)
{
    /* vitesse reelle, corrigee des timers modifies par crop_rec */
    int r = get_current_shutter_reciprocal_x1000();
    if (r <= 0) { snprintf(buf, len, "--"); return; }
    int den = (r + 500) / 1000;
    snprintf(buf, len, "1/%d", den);
}

static int card_free_mb(void)
{
    return get_free_space_32k(get_shooting_card()) / 32;
}

static int rec_mbps(void)
{
    /* debits mesures (2.5K) ou estimes, en 10 bits lossless a 23.976 i/s */
    switch (cfg_get("crop.preset_1x1"))
    {
        case 1: return 63;
        case 2: return 73;
        case 3: return 67;
        default: return 51;
    }
}

static void fmt_card(char * buf, int len)
{
    int mb = card_free_mb();
    int sec = mb / rec_mbps();
    snprintf(buf, len, "%d min  %d.%d Go", sec / 60, mb / 1024, (mb % 1024) * 10 / 1024);
}

static const char * res_short(void)
{
    static const char * r[] = { "2.5K", "2.8K", "3K", "1440p" };
    int i = cfg_get("crop.preset_1x1");
    return (i >= 0 && i < 4) ? r[i] : "?";
}

/* ---------- dessin ---------- */

#define BAR_H 34

/* Anti-clignotement : on ne repeint le fond d'une barre que si son contenu
 * a change. Sinon on reecrit le texte par-dessus lui-meme (pixels identiques,
 * donc rien ne bouge a l'ecran). */
static char last_top[64], last_bot[64];
static int last_sel = -1;

static void draw_topbar(void)
{
    char card[32], left[96], key[160];
    fmt_card(card, sizeof(card));
    int fps = fps_get_current_x1000();
    snprintf(left, sizeof(left), "%s  %d.%03d i/s  10 bits", res_short(), fps / 1000, fps % 1000);
    snprintf(key, sizeof(key), "%s|%s", left, card);

    if (strcmp(key, last_top) != 0)
    {
        bmp_fill(COLOR_BLACK, os.x0, os.y0, os.x_ex, BAR_H);
        snprintf(last_top, sizeof(last_top), "%s", key);
    }
    bmp_printf(FONT(FONT_MED, COLOR_WHITE, COLOR_BLACK), os.x0 + 8, os.y0 + 6, "%s", left);
    bmp_printf(FONT(FONT_MED, COLOR_WHITE, COLOR_BLACK) | FONT_ALIGN_RIGHT,
        os.x_max - 8, os.y0 + 6, "%s", card);
}

static void draw_bottombar(void)
{
    char sh[16], wb[16], key[64];
    fmt_shutter(sh, sizeof(sh));
    if (lens_info.wb_mode == WB_KELVIN) snprintf(wb, sizeof(wb), "%dK", lens_info.kelvin);
    else snprintf(wb, sizeof(wb), "AWB");

    const char * val[P_COUNT];
    val[P_SHUTTER]  = sh;
    val[P_APERTURE] = lens_format_aperture(lens_info.raw_aperture);
    val[P_ISO]      = lens_format_iso(lens_info.raw_iso);
    val[P_WB]       = wb;
    snprintf(key, sizeof(key), "%s|%s|%s|%s|%d", val[0], val[1], val[2], val[3], lens_is_electronic());


    int vis[P_COUNT], nvis = 0;
    for (int i = 0; i < P_COUNT; i++) if (param_visible(i)) vis[nvis++] = i;

    int y = os.y_max - BAR_H;
    int w = os.x_ex / nvis;
    int pos_sel = 0;
    for (int j = 0; j < nvis; j++) if (vis[j] == sel) pos_sel = j;

    char vkey[8]; snprintf(vkey, sizeof(vkey), "|%d", nvis);
    int dirty = (strcmp(key, last_bot) != 0) || (sel != last_sel);
    if (dirty)
    {
        bmp_fill(COLOR_BLACK, os.x0, y, os.x_ex, BAR_H);
        if (sel >= 0) bmp_fill(COLOR_WHITE, os.x0 + pos_sel * w + 4, y + 2, w - 8, BAR_H - 4);
        snprintf(last_bot, sizeof(last_bot), "%s", key);
        last_sel = sel;
    }
    for (int j = 0; j < nvis; j++)
    {
        int i = vis[j];
        int fg = (i == sel) ? COLOR_BLACK : COLOR_WHITE;
        int bg = (i == sel) ? COLOR_WHITE : COLOR_BLACK;
        bmp_printf(FONT(FONT_LARGE, fg, bg) | FONT_ALIGN_CENTER,
            os.x0 + j * w + w / 2, y + 2, "%s", val[i]);
    }
}

/* apres un effacement complet de l'ecran, il faut tout repeindre */
static void bars_invalidate(void)
{
    last_top[0] = 0; last_bot[0] = 0; last_sel = -1;
}

/* ---------- reglage de la date et de l'heure ----------
 * L'interface Canon etant coupee, son menu de date n'est plus accessible.
 * Ecriture par la fonction de la ROM qu'utilise ce menu (FF132164, voisine de
 * LoadCalendarFromRTC) : elle prend une struct tm et programme l'horloge. */
static int date_open = 0, date_field = 0;
static struct tm date_tm;

static int days_in_month(int y, int m)      /* m : 0..11 */
{
    static const int d[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    if (m == 1 && (y % 4 == 0) && (y % 100 != 0 || y % 400 == 0)) return 29;
    return d[m];
}

static void date_begin(void)
{
    memset(&date_tm, 0, sizeof(date_tm));
    LoadCalendarFromRTC(&date_tm);
    date_tm.tm_sec = 0;
    date_field = 0;
    date_open = 1;
}

static void date_step(int dir)
{
    int y = date_tm.tm_year + 1900;
    switch (date_field)
    {
        case 0: y = COERCE(y + dir, 2020, 2060); date_tm.tm_year = y - 1900; break;
        case 1: date_tm.tm_mon  = MOD(date_tm.tm_mon + dir, 12); break;
        case 2: date_tm.tm_mday = MOD(date_tm.tm_mday - 1 + dir, days_in_month(y, date_tm.tm_mon)) + 1; break;
        case 3: date_tm.tm_hour = MOD(date_tm.tm_hour + dir, 24); break;
        case 4: date_tm.tm_min  = MOD(date_tm.tm_min + dir, 60); break;
    }
    int dm = days_in_month(date_tm.tm_year + 1900, date_tm.tm_mon);
    if (date_tm.tm_mday > dm) date_tm.tm_mday = dm;
}

static void date_save(void)
{
    /* jour de la semaine (0 = dimanche), attendu par l'horloge */
    static const int t[] = { 0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4 };
    int y = date_tm.tm_year + 1900, m = date_tm.tm_mon + 1, d = date_tm.tm_mday;
    if (m < 3) y--;
    date_tm.tm_wday = (y + y / 4 - y / 100 + y / 400 + t[m - 1] + d) % 7;
    date_tm.tm_sec = 0;
    ((int (*)(struct tm *)) 0xFF132164)(&date_tm);
}

static void draw_date(void)
{
    int x = os.x0 + 60, y = os.y0 + 120, w = os.x_ex - 120, h = 200;
    bmp_fill(COLOR_BLACK, x, y, w, h);
    bmp_printf(FONT(FONT_LARGE, COLOR_WHITE, COLOR_BLACK), x + 20, y + 12, "Date et heure");
    char f[5][8];
    snprintf(f[0], 8, "%04d", date_tm.tm_year + 1900);
    snprintf(f[1], 8, "%02d", date_tm.tm_mon + 1);
    snprintf(f[2], 8, "%02d", date_tm.tm_mday);
    snprintf(f[3], 8, "%02d", date_tm.tm_hour);
    snprintf(f[4], 8, "%02d", date_tm.tm_min);
    static const char * const sep[] = { "-", "-", "   ", ":", "" };
    int cx = x + 60;
    for (int i = 0; i < 5; i++)
    {
        int fg = (i == date_field) ? COLOR_BLACK : COLOR_WHITE;
        int bg = (i == date_field) ? COLOR_WHITE : COLOR_BLACK;
        cx = bmp_printf(FONT(FONT_LARGE, fg, bg), cx, y + 80, "%s", f[i]) + cx;
        cx = bmp_printf(FONT(FONT_LARGE, COLOR_WHITE, COLOR_BLACK), cx, y + 80, "%s", sep[i]) + cx;
    }
    bmp_printf(FONT(FONT_MED, COLOR_GRAY(60), COLOR_BLACK), x + 20, y + h - 56,
        "Haut/Bas: valeur   SET: suivant   Gauche: precedent");
    bmp_printf(FONT(FONT_MED, COLOR_GRAY(60), COLOR_BLACK), x + 20, y + h - 28,
        "SET sur les minutes: enregistrer   MENU: annuler");
}

static int item_index(const struct cine_item * it);
static void draw_menu(void)
{
    if (date_open) { draw_date(); return; }
    int x = os.x0 + 60, y = os.y0 + 40;
    int w = os.x_ex - 120, h = 104 + ITEM_COUNT * 40;
    bmp_fill(COLOR_BLACK, x, y, w, h);
    bmp_printf(FONT(FONT_LARGE, COLOR_WHITE, COLOR_BLACK), x + 20, y + 12, "Reglages");
    for (int i = 0; i < ITEM_COUNT; i++)
    {
        int v = item_index(&items[i]);
        int yy = y + 50 + i * 40;
        int fg = (i == menu_sel) ? COLOR_BLACK : COLOR_WHITE;
        int bg = (i == menu_sel) ? COLOR_WHITE : COLOR_BLACK;
        bmp_fill(bg, x + 10, yy, w - 20, 38);
        bmp_printf(FONT(FONT_LARGE, fg, bg), x + 20, yy + 4, "%s", items[i].label);
        if (items[i].cfg)
            bmp_printf(FONT(FONT_LARGE, fg, bg) | FONT_ALIGN_RIGHT, x + w - 20, yy + 4,
                "%s", items[i].choices[v]);
        else
        {
            struct tm now; memset(&now, 0, sizeof(now));
            LoadCalendarFromRTC(&now);
            bmp_printf(FONT(FONT_LARGE, fg, bg) | FONT_ALIGN_RIGHT, x + w - 20, yy + 4,
                "%02d/%02d/%04d %02d:%02d", now.tm_mday, now.tm_mon + 1, now.tm_year + 1900, now.tm_hour, now.tm_min);
        }
    }
    const char * note = items[menu_sel].note;
    if (note)
        bmp_printf(FONT(FONT_MED, COLOR_GRAY(60), COLOR_BLACK), x + 20, y + h - 56, "(%s)", note);
    bmp_printf(FONT(FONT_MED, COLOR_GRAY(60), COLOR_BLACK), x + 20, y + h - 28,
        "Haut/Bas: ligne   SET/Gauche: valeur   MENU: fermer");
}

/* ---------- actions ---------- */

static void change_param(int dir)
{
    switch (sel)
    {
        case P_SHUTTER:  shutter_toggle((void*)-1, dir);  break;
        case P_APERTURE: aperture_toggle((void*)-1, dir); break;
        case P_ISO:      iso_toggle((void*)-1, dir);      break;
        case P_WB:       kelvin_toggle((void*)-1, dir);   break;
    }
    redraw_after(100);
}

/* position du choix courant dans la liste (0 si la valeur n'y figure pas) */
static int item_index(const struct cine_item * it)
{
    if (!it->cfg) return 0;
    int v = cfg_get(it->cfg);
    if (it->values[1])
    {
        for (int i = 0; i < it->count; i++) if (it->values[i] == v) return i;
        return 0;
    }
    return (v < 0 || v >= it->count) ? 0 : v;
}
static void menu_change(int dir)
{
    const struct cine_item * it = &items[menu_sel];
    if (!it->cfg) { if (dir > 0) date_begin(); return; }    /* ligne d'action : date et heure */
    int v = item_index(it) + dir;
    if (v < 0) v = it->count - 1;
    if (v >= it->count) v = 0;
    cfg_set(it->cfg, it->values[1] ? it->values[v] : v);
}

static void menu_close(void)
{
    date_open = 0;
    menu_open = 0;
    config_save();
    /* l'interface Canon est coupee : c'est nous qui effacons l'ecran */
    clrscr();
    bars_invalidate();
}

/* ---------- touches lues directement sur le MPU ----------
 *
 * En LiveView x5, Canon ne transmet pas GAUCHE/DROITE/SET a la boucle GUI :
 * ces touches sont reinterpretees (GAUCHE = memorisation d'expo, DROITE = AV,
 * SET = Q). On lit donc les touches a la source, dans la fonction de Canon qui
 * recoit les messages du MPU (RAM 0x36A0, voir docs/mpu-notes.md) :
 *     06 05 06 <id> <etat> 00      etat 1 = appui
 * HAUT 18, BAS 19, GAUCHE 1B, DROITE 1C (ou 1A), SET 20 (ou 0C), MENU 00.
 */
#define MPU_RECV_ADDR   0x36A0
#define MPU_RECV_INSTR  0xE92D407C

#define K_UP     1
#define K_DOWN   2
#define K_LEFT   3
#define K_RIGHT  4
#define K_SET    5
#define K_MENU   6
#define K_REC    7
#define K_APER   8      /* molette en mode ouverture : nouvelle ouverture dans aper_raw */
#define K_INFO   10     /* INFO : loupe de mise au point (x10 / retour x5) */
#define K_AV     9      /* DROITE : bascule de la molette vitesse / ouverture */
#define K_WHEEL  0x80   /* + nouvelle vitesse brute proposee par le MPU (dans wheel_raw) */

static volatile uint8_t keyq[16];
static volatile int keyq_w = 0, keyq_r = 0;
static volatile uint32_t last_set_us = 0;
static volatile int wheel_raw = 0;
static volatile int aper_raw = 0;
static volatile int av_state = 0;       /* 1 : le MPU a bascule la molette sur l'ouverture (touche DROITE) */
static volatile int mode_other = 0;     /* selecteur hors video : interface Canon rebranchee */
static volatile int mode_back_ms = 0;   /* heure du retour sur video (0 = pas revenu) */

static void keyq_push(int k)
{
    activity_ms = get_ms_clock();
    int w = keyq_w, nw = (w + 1) & 15;
    if (nw == keyq_r) return;           /* file pleine : on perd la touche */
    keyq[w] = k;
    keyq_w = nw;
}

/* appele depuis l'interruption de reception : rien d'autre que copier */
static void mpu_key_cbr(uint32_t * regs, uint32_t * stack, uint32_t pc)
{
    dg_mpu++;
#ifdef CINE_DIAG
    {
        const uint8_t * q = (const uint8_t *) regs[0] - 1;
        /* on garde tout sauf le trafic periodique de l'apercu (classe 09) et "une touche arrive" */
        if (q[2] != 0x09 && !(q[2] == 0x06 && q[3] == 0x26))
        {
            int i = dg_ring_n % 40;
            for (int k = 0; k < 8; k++) dg_ring[i][k] = q[k];
            dg_ring_ms[i] = get_ms_clock();
            dg_ring_n++;
            if (q[2] == 0x06 && q[3] == 0x11 && q[4] == 0 && !dg_off_seen) dg_off_seen = 1;
        }
    }
#endif
    const uint8_t * m = (const uint8_t *) regs[0] - 1;
    hook_hits++;
#ifdef CINE_SPY
    { extern void spy_add(int, const uint8_t *, int); extern volatile int spy_urgent;
      spy_add(1, m, m[0]);
      if (m[2] == 0x06 && m[3] == 0x22) spy_urgent = 1; }
#endif
    /* molette : le MPU propose la nouvelle vitesse (06 05 01 05 vv 00).
     * Avec le declencheur verrouille, Canon la refuse : on l'applique nous-memes. */
    if (m[1] == 0x05 && m[2] == 0x01 && m[3] == 0x05)
    {
        wheel_raw = m[4];
        keyq_push(K_WHEEL);
        return;
    }
    /* Apres DROITE (touche AV), la molette du MPU agit sur l'ouverture (01 06).
     * Avec un objectif manuel elle n'envoie plus rien (releve dans MPU.LOG). */
    if (m[1] == 0x05 && m[2] == 0x01 && m[3] == 0x06)
    {
        aper_raw = m[4];
        keyq_push(K_APER);
        return;
    }
#ifdef CINE_HYBRID
    {
        /* Selecteur de mode (molette du dessus). Hors mode video, Canon doit tout
         * reorganiser et a besoin de son interface : on la rebranche AVANT qu'il
         * traite le message, et on affiche un avis. De retour sur video (06 22 01),
         * la tache des touches recoupe l'interface une fois l'apercu revenu. */
        extern volatile int hybrid_cut;
        if (m[1] == 0x05 && m[2] == 0x06 && m[3] == 0x22)
        {
            if (m[4] == 0x01) { mode_back_ms = get_ms_clock(); }
            else { hybrid_cut = 0; mode_other = 1; mode_back_ms = 0; }
        }
        else if (m[1] == 0x05 && m[2] == 0x01 && m[3] == 0x00 && hybrid_cut)
        {
            /* changement de mode de prise de vue : meme precaution */
            hybrid_cut = 0; mode_other = 1;
            if (!mode_back_ms) mode_back_ms = 0;
        }
    }
#endif
    /* GAUCHE (touche etoile) : en apercu, le MPU l'envoie comme un debut de
     * mesure (06 04 05 00). Le declencheur etant verrouille, ce message ne peut
     * venir que d'elle. Canon ne le voit pas (transforme en fin de mesure). */
    if (lv && m[1] == 0x04 && m[2] == 0x05 && m[3] == 0x00)
    {
        ((uint8_t *) m)[3] = 0x0B;
        keyq_push(K_LEFT);
        return;
    }
    if (m[1] != 0x05 || m[2] != 0x06) return;

#ifdef CINE_HYBRID
    /* Interrupteur sur OFF (06 05 06 11 00). Canon doit fermer l'apercu et
     * derouler son extinction : il lui faut son interface. Mesure avec un
     * objectif autofocus : interface coupee, le MPU repetait ce message sans fin
     * et l'appareil restait bloque, LED clignotante. On la rebranche avant que
     * Canon traite le message, et nos taches ne touchent plus a rien. */
    if (m[3] == 0x11)
    {
        extern volatile int hybrid_cut;
        if (m[4] == 0x00) { cine_off = 1; hybrid_cut = 0; }
        return;
    }
#endif

    /* Canon ne doit plus voir ces touches du tout : sinon il redessine son
     * interface a chaque appui (clignotement). On remplace leur numero par 26
     * ("une touche arrive"), que Canon ignore. RECORD (21) reste a Canon. */
    int id = m[3];
    if (lv && (id == 0x00 || id == 0x01 || id == 0x03 || id == 0x0C || id == 0x18 || id == 0x19 ||
               id == 0x1A || id == 0x1B || id == 0x1C || id == 0x20))
        ((uint8_t *) m)[3] = 0x26;

    /* DROITE (touche AV) est une bascule : le MPU envoie 1C 01 puis 1C 00,
     * un message par appui. Elle fait passer la molette de la vitesse a
     * l'ouverture, dans le MPU lui-meme : on suit seulement son etat. */
    if (id == 0x1C) { av_state = m[4]; keyq_push(K_AV); return; }
    if (m[4] != 0x01) return;
    uint32_t now = *(volatile uint32_t *) 0xC0242014;
    switch (id)
    {
        case 0x18: keyq_push(K_UP);    break;
        case 0x19: keyq_push(K_DOWN);  break;
        case 0x1B: keyq_push(K_LEFT);  break;
        case 0x1A: keyq_push(K_RIGHT); break;
        case 0x00: keyq_push(K_MENU);  break;
        case 0x01: keyq_push(K_INFO);  break;
        case 0x21: keyq_push(K_REC);   break;
        case 0x20: last_set_us = now; keyq_push(K_SET); break;
        case 0x0C:
            /* SET arrive parfois aussi en 0C : un seul appui si 20 vient d'arriver */
            if (((now - last_set_us) & 0xFFFFF) > 300000) keyq_push(K_SET);
            break;
    }
}

static int cine_cut(void)
{
#ifdef CINE_HYBRID
    extern volatile int hybrid_cut;
    return hybrid_cut;
#else
    return 0;
#endif
}

static volatile int relock_at = 0;
static volatile int av_dirty = 0;       /* l'etat de la molette a change : bandeau a redessiner */
static void cine_unlock(void)
{
    if (icu_uilock & 0xFFFF) gui_uilock(UILOCK_NONE);
    relock_at = get_ms_clock() + 1500;
}

/* ---------- mise au point motorisee (dans la loupe) ---------- */
static const char * focus_msg = 0;      /* raison d'un refus, affichee quelques secondes */
static int focus_msg_until = 0;

static void focus_move(int dir, int stepsize, int steps)
{
    const char * why = 0;
    if (!lens_is_electronic())      why = " Objectif manuel : pas de moteur ";
    else if (is_manual_focus())     why = " Mets le commutateur de l'objectif sur AF ";
    else
    {
        /* l'autofocus continu de Canon refuse les commandes : on le coupe */
        if (is_continuous_af())
        {
            int off = 0;
            cine_unlock();
            prop_request_change_wait(PROP_MOVIE_SERVO_AF, &off, 4, 500);
        }
        if (is_continuous_af())     why = " Autofocus continu actif : commande refusee ";
        else
        {
            cine_unlock();
            /* un seul pas : on attend la confirmation de l'objectif. Plusieurs pas :
             * envoyes a la suite sans attendre (10 ms d'ecart), pour un mouvement
             * continu plutot que des a-coups ; Magic Lantern limite lui-meme le
             * nombre d'ordres en attente. */
            int ok = (steps > 1) ? lens_focus(dir * steps, stepsize, 0, 10)
                                 : lens_focus(dir, stepsize, 1, 0);
            if (!ok) why = " L'objectif n'a pas repondu ";
        }
    }
    if (why) { focus_msg = why; focus_msg_until = get_ms_clock() + 2500; }
    else if (focus_msg) { focus_msg_until = 1; }      /* efface l'ancien message */
}

static void cine_key(int k)
{
    if (screen_off)
    {
        /* premier appui : il rallume seulement l'ecran */
        /* par la tache d'interface de Canon, comme le fait Magic Lantern :
         * appele directement d'ici, l'ecran ne se rallumait pas */
        display_on();
        for (int i = 0; i < 40 && !DISPLAY_IS_ON; i++) msleep(50);
        cine_stage_val("V2 reveil demande : touche / ecran allume", k, DISPLAY_IS_ON);
        screen_off = 0;
        msleep(200);
        clrscr(); bars_invalidate();
        if (menu_open) draw_menu();
        return;
    }
    if (!lv || splash_active) return;
    if (mode_other) return;         /* hors mode video : nos commandes sont inactives */
    if (k == K_REC)
    {
#ifdef CINE_HYBRID
        /* l'interface Canon est coupee : c'est nous qui lancons et arretons la prise */
        extern void cine_raw_rec_toggle(void);
        if (menu_open) menu_close();
        /* la prise se fait toujours en x5 : on quitte la loupe d'abord */
        if (!RECORDING && lv_dispsize == 10)
        {
            cine_unlock();
            set_lv_zoom(5);
            for (int i = 0; i < 20 && lv_dispsize != 5; i++) msleep(50);
            msleep(200);
            clrscr(); bars_invalidate();
        }
        cine_raw_rec_toggle();
#endif
        return;
    }
    if (RECORDING) return;          /* pendant la prise, seul RECORD agit */
    last_key = k; key_count++;

    if (menu_open && date_open)
    {
        switch (k)
        {
            case K_MENU:  date_open = 0; break;                       /* annuler */
            case K_UP:    date_step(1);  break;
            case K_DOWN:  date_step(-1); break;
            case K_LEFT:  if (date_field > 0) date_field--; break;
            case K_SET:
                if (date_field < 4) date_field++;
                else { date_save(); date_open = 0; }
                break;
            default: return;
        }
        if (!date_open) { clrscr(); }
        draw_menu();
        return;
    }
    if (menu_open)
    {
        switch (k)
        {
            case K_MENU:  menu_close(); return;
            case K_UP:    menu_sel = MOD(menu_sel - 1, ITEM_COUNT); break;
            case K_DOWN:  menu_sel = MOD(menu_sel + 1, ITEM_COUNT); break;
            case K_LEFT:  menu_change(-1); break;
            case K_SET:   menu_change(1); break;
        }
        draw_menu();
        return;
    }

    switch (k)
    {
        case K_MENU:
            if (RECORDING) return;
            menu_open = 1;
            draw_menu();
            return;
        /* commandes directes, sans selection :
         *   molette    : vitesse (geree par Canon/MPU)
         *   HAUT/BAS   : ISO
         *   DROITE     : balance des blancs +
         *   GAUCHE/SET : balance des blancs - */
        /* Canon refuse les changements de reglage tant que le declencheur est
         * verrouille : on deverrouille le temps du changement, la tache cine
         * remet le verrou ensuite */
        /* Dans la loupe, ces quatre touches pilotent le moteur de mise au point
         * (objectif autofocus, commutateur sur AF) : HAUT/BAS par 50 pas fins
         * enchaines, SET/GAUCHE par un seul pas fin. Sur l'appareil, les tailles
         * 2 et 3 de Canon ne se distinguaient pas de la 1. Jamais pendant une
         * prise (filtre plus haut). */
        case K_UP:
            if (lv_dispsize == 10) { focus_move( 1, 1, 50); return; }
            cine_unlock(); iso_toggle((void*)-1, 1);     break;
        case K_DOWN:
            if (lv_dispsize == 10) { focus_move(-1, 1, 50); return; }
            cine_unlock(); iso_toggle((void*)-1, -1);    break;
        case K_SET:
            if (lv_dispsize == 10) { focus_move( 1, 1, 1); return; }
            cine_unlock(); kelvin_toggle((void*)-1, 1);  break;
        case K_LEFT:
            if (lv_dispsize == 10) { focus_move(-1, 1, 1); return; }
            cine_unlock(); kelvin_toggle((void*)-1, -1); break;
        case K_AV:    av_dirty = 1; return;
        case K_INFO:
            /* loupe : meme zone du capteur, agrandie deux fois, pour faire le point */
            if (lv_dispsize == 5 || lv_dispsize == 10)
            {
                cine_unlock();
                set_lv_zoom(lv_dispsize == 10 ? 5 : 10);
                av_dirty = 1;
            }
            return;
        case K_APER:
            if (aper_raw && aper_raw != lens_info.raw_aperture)
            {
                cine_unlock();
                lens_set_rawaperture(aper_raw);
            }
            break;
        case K_WHEEL:
            if (wheel_raw && wheel_raw != lens_info.raw_shutter)
            {
                cine_unlock();
                lens_set_rawshutter(wheel_raw);
            }
            break;
    }
    redraw_after(50);
}

#ifdef CINE_DIAG
void cine_stage_dump(const char * file)
{
    static char buf[6000];
    int len = 0, n = bs_n;
    extern volatile int hybrid_cut;
    for (int i = 0; i < n; i++)
        len += snprintf(buf + len, sizeof(buf) - len, "%d %s : %x %x\n", bs[i].ms, bs[i].name, bs[i].a, bs[i].b);
    len += snprintf(buf + len, sizeof(buf) - len, "fin t=%d splash=%d autre=%d coupe=%d lv=%d zoom=%d lms=%d verrou=%x fb=%d crochet=%d messages_mpu=%d touches=%d menu=%d\n",
        (int)get_ms_clock(), splash_active, mode_other, hybrid_cut, lv, lv_dispsize, lv_movie_select, icu_uilock,
        canon_gui_front_buffer_disabled(), hook_state, dg_mpu, dg_keys, menu_open);
    len += snprintf(buf + len, sizeof(buf) - len, "dessin Canon reactive : %d fois | redessins demandes par ML : %d\n", dg_fb_lost, dg_redraws);
    {
        int n = dg_ring_n, first = n > 40 ? n - 40 : 0;
        len += snprintf(buf + len, sizeof(buf) - len, "derniers messages du MPU (%d au total) :\n", n);
        for (int j = first; j < n; j++)
        {
            uint8_t * q = dg_ring[j % 40];
            len += snprintf(buf + len, sizeof(buf) - len, "  %d  %02x %02x %02x %02x %02x %02x %02x\n",
                            dg_ring_ms[j % 40], q[0], q[1], q[2], q[3], q[4], q[5], q[6]);
        }
    }
    len += snprintf(buf + len, sizeof(buf) - len, "config: crop.preset=%d bit_depth=%d preset_1x1=%d raw.video=%d res_x=%d hacks=%d sd_oc=%d | lens_elec=%d mf=%d dispsize=%d\n",
        get_config_var("crop.preset"), get_config_var("crop.bit_depth"), get_config_var("crop.preset_1x1"), get_config_var("raw.video.enabled"),
        get_config_var("raw.res_x"), get_config_var("raw.small.hacks"), get_config_var("sd.sd_overclock"), lens_is_electronic(), is_manual_focus(), lv_dispsize);
    { extern int cine_zebra_diag(char *, int); len += cine_zebra_diag(buf + len, sizeof(buf) - len); }
    { extern int cine_raw_diag(char *, int); len += cine_raw_diag(buf + len, sizeof(buf) - len); }
    len += snprintf(buf + len, sizeof(buf) - len, "apercu mlv: raw.preview=%d res_x=%d crop.preset=%d\n", get_config_var("raw.preview"), get_config_var("raw.res_x"), get_config_var("crop.preset"));
    FILE * f = FIO_CreateFile(file);
    if (f) { FIO_WriteFile(f, buf, len); FIO_CloseFile(f); }
}
#else
void cine_stage_dump(const char * file) { }
#endif

/* Pour le dessin de Magic Lantern (peaking) : -1 = interface Canon branchee,
 * a lui de juger ; 1 = ecran libre ; 0 = ne rien dessiner (menu, logo, prise). */
int cine_overlay_state(void)
{
    if (!cine_cut()) return -1;
    return !menu_open && !splash_active && !mode_other && !RECORDING;
}

/* ---------- redessin demande par Magic Lantern ----------
 * ML appelle redraw() pour effacer ses propres dessins (zebras, peaking, avis).
 * Interface Canon coupee, ce n'est pas a Canon de redessiner : on efface et on
 * refait nos barres, depuis notre tache d'ecran. */
static volatile int redraw_req = 0;
void cine_redraw_request(void) { redraw_req = 1; dg_redraws++; }

static void cine_splash(void);
static void cine_key_task(void * unused)
{
    cine_stage("K1 tache touches");
    hook_state = -8;
    /* crochet sur le MPU des le depart (le selecteur de mode est suivi tout de
     * suite), puis le logo. Pas de tache a part pour le logo : une tache de
     * plus empechait celle-ci de demarrer. Les touches restent sans effet
     * tant que le logo est affiche. */
    hook_state = patch_hook_function(MPU_RECV_ADDR, MPU_RECV_INSTR, mpu_key_cbr, "cine keys");
    cine_stage("K2 crochet pose");
    cine_splash();
    cine_stage("K3 logo fini");
#ifdef CINE_SPY
    { extern void spy_install(void); spy_install(); }
#endif
    keyq_r = keyq_w;
    while (1)
    {
        if (cine_off)
        {
            static int released = 0;
            if (!released)
            {
                released = 1;
                if (canon_gui_front_buffer_disabled()) canon_gui_enable_front_buffer(0);
            }
#ifdef CINE_DIAG
            if (dg_off_seen == 1) { dg_off_seen = 2; cine_stage_val("OFF vu : autre / coupe", mode_other, cine_cut()); }
            { static int t0 = 0, done = 0; if (!t0) t0 = get_ms_clock();
              if (!done && (int)get_ms_clock() - t0 > 1500) { done = 1; cine_stage_dump("ML/LOGS/ARRET.LOG"); } }
#endif
            msleep(50);
            continue;
        }
        while (keyq_r != keyq_w)
        {
            int k = keyq[keyq_r];
            keyq_r = (keyq_r + 1) & 15;
            dg_keys++;
            cine_key(k);
        }
#ifdef CINE_SPY
        { extern void spy_poll(void); spy_poll(); }
#endif
#ifdef CINE_HYBRID
        /* retour sur video : on recoupe l'interface Canon quand l'apercu est revenu */
        if (mode_other && mode_back_ms && lv && get_ms_clock() - mode_back_ms > 2500)
        {
            extern volatile int hybrid_cut;
            gui_uilock(UILOCK_SHUTTER);
            msleep(200);
            hybrid_cut = 1;
            mode_other = 0; mode_back_ms = 0;
            clrscr();
            bars_invalidate();
        }
#endif
        { static int done = 0; if (!done && (int)get_ms_clock() > 15000) { done = 1; cine_stage_dump("ML/LOGS/BOOTK.LOG"); } }
#ifdef CINE_DIAG
        /* 3 s apres le premier appui, puis a l'extinction : etat ecrit sur la carte */
        if (dg_keys && !dg_dump_key_at) dg_dump_key_at = get_ms_clock() + 3000;
        if (dg_dump_key_at > 1 && (int)get_ms_clock() > dg_dump_key_at) { dg_dump_key_at = 1; cine_stage_dump("ML/LOGS/TOUCHE.LOG"); }
        { static int at = 0, done = 0; if (dg_keys >= 6 && !at) at = get_ms_clock() + 4000;
          if (at && !done && (int)get_ms_clock() > at) { done = 1; cine_stage_dump("ML/LOGS/TOUCHE6.LOG"); } }
#endif
        /* Canon reactive son dessin a l'ecran quand un reglage change :
         * on le renvoie dans le tampon cache aussitot (toutes les 10 ms) */
        if (lv && !gui_menu_shown() && !canon_gui_front_buffer_disabled())
        {
            dg_fb_lost++;
            canon_gui_disable_front_buffer();
            clrscr();
            bars_invalidate();
            if (menu_open) draw_menu();
        }
        msleep(10);
    }
}
TASK_CREATE("cine_key_task", cine_key_task, 0, 0x12, 0x1000);

/* appele en tete de handle_common_events_by_feature : 0 = evenement consomme.
 * Les actions viennent du MPU (ci-dessus) ; ici on empeche seulement Canon et
 * ML de reagir aux memes touches. */
int cine_handle_event(struct event * event)
{
    int k = event->param;

    /* le menu ML ne doit jamais s'ouvrir (appui long TRASH) */
    if (k == BGMT_TRASH) return 0;

    /* ecran tactile desactive completement */
    /* ecran tactile desactive completement (le double toucher ouvrirait ML) */
    if (k == BGMT_TOUCH_1_FINGER || k == BGMT_UNTOUCH_1_FINGER ||
        k == BGMT_TOUCH_2_FINGER || k == BGMT_UNTOUCH_2_FINGER ||
        k == BGMT_TOUCH_MOVE || k == BGMT_TOUCH_PINCH_START || k == BGMT_TOUCH_PINCH_STOP)
        return 0;

    if (!lv) return 1;

    /* pendant la prise : tout est ignore sauf RECORD (BGMT_REC / BGMT_LV) */
    if (RECORDING)
        return (k == BGMT_REC || k == BGMT_LV) ? 1 : 0;

    switch (k)
    {
        case BGMT_MENU:
        case BGMT_PRESS_UP:    case BGMT_UNPRESS_UP:
        case BGMT_PRESS_DOWN:  case BGMT_UNPRESS_DOWN:
        case BGMT_PRESS_LEFT:  case BGMT_UNPRESS_LEFT:
        case BGMT_PRESS_RIGHT: case BGMT_UNPRESS_RIGHT:
        case BGMT_PRESS_SET:   case BGMT_UNPRESS_SET:
        case BGMT_Q_SET:
        case BGMT_PLAY:          /* album : rien */
        case BGMT_INFO:          /* info : rien (l'interface Canon reste cachee) */
            return 0;

        case BGMT_WHEEL_LEFT:
        case BGMT_WHEEL_RIGHT:
            return menu_open ? 0 : 1;
    }
    return menu_open ? 0 : 1;
}

int cine_menu_is_open(void)
{
    return menu_open;
}

/* ---------- zoom x5 des le demarrage de l'apercu ---------- */

static void bars_invalidate(void);
static volatile int x5_pending = 0;
static volatile int x5_masked = 0;      /* calque noir pose, a retirer en x5 */
static struct semaphore * x5_sem = 0;

static void cine_force_x5(void)
{
    if (!lv || RECORDING || lv_dispsize != 1) return;
    /* calque noir opaque : l'apercu plein capteur ne s'affiche jamais */
    if (!splash_active) bmp_fill(COLOR_BLACK, os.x0, os.y0, os.x_ex, os.y_ex);
    x5_masked = 1;
    set_lv_zoom(5);
    x5_pending = 0;
}

/* Canon annonce un apercu en x1 : on reveille tout de suite la tache x5 */
PROP_HANDLER(PROP_LV_DISPSIZE)
{
    if (buf[0] == 1)
    {
        x5_pending = 1;
        if (x5_sem) give_semaphore(x5_sem);
    }
}

/* Tache prioritaire dediee au passage en x5. Elle mesure aussi, une fois,
 * le temps entre l'apparition de l'apercu et le cadrage correct, et l'ecrit
 * dans ML/LOGS/CINE.LOG pour qu'on sache combien dure l'ecran noir. */
static void cine_x5_task(void * unused)
{
    x5_sem = create_named_semaphore("cine_x5", 0);
    int t_boot = get_ms_clock();
    int t_lv = 0, t_x5 = 0, logged = 0;

    TASK_LOOP
    {
        take_semaphore(x5_sem, 20);
        if (cine_off) continue;
        /* Canon redessine son interface quand un reglage change (ses dialogues
         * recoivent les proprietes sans passer par sa tache d'interface). La tache
         * des touches le masque toutes les 10 ms, mais elle est occupee pendant
         * qu'elle applique un reglage : on le fait aussi d'ici, toutes les 20 ms. */
        if (lv && cine_cut() && !splash_active && !gui_menu_shown() && !canon_gui_front_buffer_disabled())
        {
            dg_fb_lost++;
            canon_gui_disable_front_buffer();
            clrscr();
            bars_invalidate();
            if (menu_open) draw_menu();
        }
        if (lv && !t_lv) t_lv = get_ms_clock();
        if (lv && lv_dispsize == 1 && !RECORDING && !menu_open && !gui_menu_shown())
            cine_force_x5();
        if (lv && lv_dispsize == 5 && t_lv && !t_x5) t_x5 = get_ms_clock();

        /* cadrage correct : on retire le calque noir (transparent = 0) */
        if (x5_masked && lv && lv_dispsize == 5 && !splash_active)
        {
            msleep(150);
            clrscr();
            bars_invalidate();
            x5_masked = 0;
        }

        if (t_x5 && !logged)
        {
            FIO_CreateDirectory("ML/LOGS");
            FILE * f = FIO_CreateFile("ML/LOGS/CINE.LOG");
            if (f)
            {
                my_fprintf(f, "demarrage -> apercu : %d ms\n", t_lv - t_boot);
                my_fprintf(f, "apercu -> x5        : %d ms\n", t_x5 - t_lv);
                FIO_CloseFile(f);
            }
            logged = 1;
        }
    }
}

TASK_CREATE("cine_x5_task", cine_x5_task, 0, 0x19, 0x1000);

/* ---------- pendant la prise : ecran noir, compteur, restant ---------- */

/* nom du fichier de la prise en cours (ou de la derniere), sans le dossier */
static const char * take_name(void)
{
    extern char * raw_movie_filename;
    const char * p = raw_movie_filename;
    if (!p || !p[0]) return "";
    const char * b = p;
    for (const char * c = p; *c; c++) if (*c == '/') b = c + 1;
    return b;
}

static void draw_recording(int elapsed_s)
{
    int mb = card_free_mb();
    int left = mb / rec_mbps();

    /* le calque noir opaque masque l'image : le processeur n'affiche plus rien d'utile */
    bmp_fill(COLOR_BLACK, os.x0, os.y0, os.x_ex, os.y_ex);

    int cx = os.x0 + os.x_ex / 2;
    int cy = os.y0 + os.y_ex / 2;

    /* point rouge clignotant */
    if (elapsed_s % 2 == 0)
        fill_circle(cx - 150, cy - 18, 14, COLOR_RED);

    bmp_printf(FONT(FONT_SANS_32, COLOR_WHITE, COLOR_BLACK) | FONT_ALIGN_CENTER, cx + 20, cy - 40,
        "%02d:%02d", elapsed_s / 60, elapsed_s % 60);

    bmp_printf(FONT(FONT_LARGE, COLOR_GRAY(70), COLOR_BLACK) | FONT_ALIGN_CENTER, cx, cy + 40,
        "reste %d min   %d.%d Go", left / 60, mb / 1024, (mb % 1024) * 10 / 1024);

    bmp_printf(FONT(FONT_MED, COLOR_GRAY(50), COLOR_BLACK) | FONT_ALIGN_CENTER, cx, cy + 80,
        "%s  10 bits", res_short());

    bmp_printf(FONT(FONT_MED, COLOR_GRAY(70), COLOR_BLACK) | FONT_ALIGN_CENTER, cx, cy + 110,
        "%s", take_name());
}

int cine_is_recording_screen(void)
{
    return RECORDING;
}

/* reglages imposes au demarrage : 1:1 crop, 10 bits, RAW, peaking.
 * Applique apres le chargement de la config ML et de celle des modules,
 * sinon ces fichiers ecraseraient nos valeurs. */

/* ---------- logo au demarrage : blanc sur noir, au-dessus de tout ---------- */

static void draw_logo(void)
{
    /* tres tot au demarrage, la geometrie de l'ecran n'est pas encore connue */
    int sx = os.x_ex ? os.x0 : 0, sy = os.y_ex ? os.y0 : 0;
    int sw = os.x_ex ? os.x_ex : 720, sh = os.y_ex ? os.y_ex : 480;
    int x0 = sx + (sw - LOGO_W) / 2;
    int y0 = sy + (sh - LOGO_H) / 2;
    bmp_fill(COLOR_BLACK, sx, sy, sw, sh);
    int i = 0;
    for (int y = 0; y < LOGO_H; y++)
    {
        int nseg = logo_rle[i++], x = 0;
        for (int j = 0; j < nseg; j++)
        {
            int len = logo_rle[i++];
            if ((j & 1) && len) bmp_fill(COLOR_WHITE, x0 + x, y0 + y, len, 1);
            x += len;
        }
    }
}

/* Appele par le demarrage (boot-hack.c) des que l'ecran existe, avant meme le
 * lancement de nos taches : Canon dessine dans le tampon cache et le logo
 * occupe l'ecran. */
void cine_early_logo(void)
{
    WINSYS_BMP_DIRTY_BIT_NEG = 1;
    draw_logo();
}

static void cine_splash(void)
{
    /* au plus tot : des que l'ecran est utilisable */
    while (!bmp_vram()) msleep(10);
    int t0 = get_ms_clock();
    /* Le logo reste jusqu'a ce que tout soit pret : apercu en x5 stable et
     * interface Canon coupee (on ne voit ni Canon ni le passage x1 -> x5).
     * Au moins 1,2 s pour qu'il soit lisible, 12 s au maximum. */
    int stable = 0;
    int lx = os.x0 + (os.x_ex - LOGO_W) / 2, ly = os.y0 + (os.y_ex - LOGO_H) / 2;
    BMP_LOCK( draw_logo(); )
    while (1)
    {
        /* surveillance rapide : si Canon a efface l'ecran (coin noir ou point
         * blanc du logo disparu), on repeint aussitot */
        msleep(10);
        /* tampon cache seulement une fois le LiveView lance : plus tot, ca
         * derange l'initialisation de l'interface Canon */
        if (lv) canon_gui_disable_front_buffer();
        if (bmp_getpixel(os.x0 + 2, os.y0 + 2) != COLOR_BLACK ||
            bmp_getpixel(lx + 11, ly) != COLOR_WHITE ||
            bmp_getpixel(os.x0 + os.x_ex - 3, os.y0 + os.y_ex - 3) != COLOR_BLACK)
        {
            BMP_LOCK( draw_logo(); )
        }
        int t = get_ms_clock() - t0;
        if (lv && lv_dispsize == 5) stable += 10; else stable = 0;
        {
            extern volatile int hybrid_cut;
            if (t >= 1200 && stable >= 500 && hybrid_cut) break;
            if (t >= 1500 && mode_other) break;     /* selecteur hors video : avis a l'ecran */
            if (t >= 12000) break;
        }
    }
    splash_active = 0;
    clrscr();
    bars_invalidate();
}

static void cine_task(void * unused)
{
#ifdef CINE_HYBRID
    {
        /* on laisse Canon finir son demarrage et lancer l'apercu (15 s au plus),
         * on verrouille le declencheur, puis on coupe son interface */
        extern volatile int hybrid_cut;
        cine_stage("C1 tache ecran");
        for (int i = 0; i < 300 && !lv; i++) msleep(50);
        cine_stage("C2 apercu vu");
        msleep(800);
        cine_stage("C3 avant decision");
        if (is_movie_mode())
        {
            gui_uilock(UILOCK_SHUTTER);
            msleep(150);
            hybrid_cut = 1;
        }
        else
        {
            /* demarrage avec le selecteur sur photo ou automatique : on laisse
             * l'interface Canon branchee et on affiche l'avis ; le retour sur
             * video (06 22 01) fera la coupure */
            mode_other = 1;
        }
    }
#endif
    cine_stage_val("C4 decision : autre / coupe", mode_other, cine_cut());
    int settings_at = get_ms_clock() + 4000;   /* reglages forces une fois la configuration chargee */
    int settings_done = 0;

    int start_ms = 0;
    int was_rec = 0;
    int take_s = 0, take_until = 0;
    TASK_LOOP
    {
        /* Reglages forces. Pas avant 4 s : plus tot, la configuration n'est pas
         * encore chargee et cette tache restait bloquee (plus de barres). */
        if (!settings_done && get_ms_clock() > settings_at)
        {
            settings_done = 1;
        if (get_config_var("crop.preset") != 1)    set_config_var("crop.preset", 1);
        if (get_config_var("crop.bit_depth") != 3) set_config_var("crop.bit_depth", 3);
        set_config_var("raw.video.enabled", 1);
        set_config_var("raw.res_x", 11);           /* largeur max : le preset crop decide */
        set_config_var("raw.small.hacks", 2);
        set_config_var("raw.preview_toggle", 0);   /* reglage d'origine ; le declencheur est verrouille de toute facon */
        /* graphiques ML retires de l'ecran : ils clignotent et ne servent pas ici */
        set_config_var("hist.draw", 0);
        set_config_var("waveform.draw", 0);
        /* zebras : au choix dans le menu ; toujours mesures sur le RAW (vraie
         * saturation du capteur), surexposition seulement */
        set_config_var("raw.preview", 1);          /* apercu temps reel de Canon : il montre deja tout le cadre enregistre */
        set_config_var("raw.zebra", 1);
        set_config_var("zebra.raw.under", 0);
        set_config_var("falsecolor.draw", 0);
        }

        { static int done = 0; if (!done && (int)get_ms_clock() > 20000) { done = 1; cine_stage_dump("ML/LOGS/BOOTC.LOG"); } }
        if (cine_off) { msleep(100); continue; }     /* extinction : plus aucun dessin ni verrou */
        if (splash_active) { msleep(100); continue; }
        if (redraw_req)
        {
            redraw_req = 0;
            if (cine_cut() && !RECORDING && !screen_off)
            {
                clrscr();
                bars_invalidate();
                if (menu_open) draw_menu();
            }
        }
        /* DIAG provisoire : 20 s apres une mise en veille, etat ecrit sur la carte */
        if (sleep_dump_at && (int)get_ms_clock() > sleep_dump_at)
        {
            sleep_dump_at = 0;
            cine_stage_val("V3 20 s apres : messages mpu / touches", dg_mpu, dg_keys);
            cine_stage_val("V3 ecran eteint par nous / ecran allume", screen_off, DISPLAY_IS_ON);
            cine_stage_dump("ML/LOGS/VEILLE.LOG");
        }
        /* veille de l'ecran : jamais pendant une prise, ni menu ouvert */
        {
            static const int mins[] = { 0, 1, 3, 5 };
            int m = mins[COERCE(cine_sleep, 0, 3)];
            if (RECORDING || menu_open || mode_other) activity_ms = get_ms_clock();
            if (m && !screen_off && lv && DISPLAY_IS_ON &&
                (int)(get_ms_clock() - activity_ms) > m * 60000)
            {
                screen_off = 1;
                display_off();
                msleep(300);
                cine_stage_val("V1 veille : messages mpu / ecran allume", dg_mpu, DISPLAY_IS_ON);
                sleep_dump_at = get_ms_clock() + 20000;
            }
        }

        /* Interface Canon jamais visible en LiveView : Canon dessine dans le
         * tampon arriere (meme mecanisme que "Clear overlays" de ML), nos barres
         * restent dessinees directement a l'ecran. */
        if (lv && !gui_menu_shown())
        {
            if (!canon_gui_front_buffer_disabled())
            {
                canon_gui_disable_front_buffer();
                clrscr();
                bars_invalidate();
                if (menu_open) draw_menu();
            }
        }
        else if (canon_gui_front_buffer_disabled())
            canon_gui_enable_front_buffer(1);

        if (RECORDING)
        {
            if (!was_rec) { start_ms = get_ms_clock(); was_rec = 1; }
            draw_recording((get_ms_clock() - start_ms) / 1000);
            msleep(500);
        }
        else
        {
            if (was_rec)
            {
                was_rec = 0; clrscr(); bars_invalidate();
                /* rappel de la prise terminee : nom du fichier et duree, 6 secondes */
                take_s = (get_ms_clock() - start_ms) / 1000;
                take_until = get_ms_clock() + 6000;
            }
            if (take_until)
            {
                if ((int)get_ms_clock() > take_until || menu_open)
                {
                    take_until = 0;
                    if (!menu_open) { clrscr(); bars_invalidate(); }
                }
                else if (lv && !mode_other)
                    bmp_printf(FONT(FONT_MED, COLOR_WHITE, COLOR_BLACK) | FONT_ALIGN_CENTER,
                               os.x0 + os.x_ex / 2, os.y_max - BAR_H - 34,
                               " %s   %02d:%02d ", take_name(), take_s / 60, take_s % 60);
            }

            if (lv && lv_dispsize == 1) bars_invalidate();

            /* verrou Canon du declencheur : pas de photo */
            /* verrou exact : declencheur seulement. Si Canon a laisse un verrou
             * plus large (fleches, etc.), le MPU n'envoie plus les touches. */
            if (lv && !(icu_uilock & UILOCK_SHUTTER) && get_ms_clock() > relock_at)
                gui_uilock(UILOCK_SHUTTER);



            if (mode_other)
            {
                bmp_printf(FONT(FONT_LARGE, COLOR_WHITE, COLOR_BLACK) | FONT_ALIGN_CENTER,
                           os.x0 + os.x_ex / 2, os.y0 + os.y_ex / 2 - 20, " Remets le selecteur sur VIDEO ");
                bars_invalidate();
            }
            else if (lv && !menu_open && (cine_cut() || (!gui_menu_shown() && display_idle())))
            {
                if (av_dirty) { av_dirty = 0; clrscr(); bars_invalidate(); }
                /* fond d'une barre efface par un autre dessin : on la refait */
                if (bmp_getpixel(os.x0 + 2, os.y0 + 2) != COLOR_BLACK) bars_invalidate();
                BMP_LOCK( draw_topbar(); draw_bottombar(); )
                if (lv_dispsize == 10)
                    bmp_printf(FONT(FONT_MED, COLOR_BLACK, COLOR_YELLOW) | FONT_ALIGN_CENTER,
                               os.x0 + os.x_ex / 2, os.y0 + 60,
                               lens_is_electronic() ? " LOUPE : HAUT/BAS point, SET/GAUCHE fin, INFO sortir "
                                                    : " LOUPE x2 : INFO pour revenir ");
                if (focus_msg)
                {
                    if ((int)get_ms_clock() > focus_msg_until || lv_dispsize != 10)
                    {
                        focus_msg = 0; av_dirty = 1;
                    }
                    else
                        bmp_printf(FONT(FONT_MED, COLOR_WHITE, COLOR_RED) | FONT_ALIGN_CENTER,
                                   os.x0 + os.x_ex / 2, os.y0 + 90, "%s", focus_msg);
                }
                if (av_state)
                    bmp_printf(FONT(FONT_MED, COLOR_BLACK, COLOR_YELLOW) | FONT_ALIGN_CENTER,
                               os.x0 + os.x_ex / 2, os.y0 + os.y_ex - 70,
                               lens_is_electronic() ? " Molette : OUVERTURE (DROITE pour revenir) "
                                                    : " Molette inactive : appuie sur DROITE ");
            }
            msleep(250);
        }
    }
}

TASK_CREATE("cine_task", cine_task, 0, 0x1e, 0x1000);
