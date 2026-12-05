/* mpuspy : journal des messages entre Canon et le MPU (outil de mise au point).
 *
 * Pas de tache ni de crochet propre cote reception : cine.c appelle spy_add()
 * depuis son crochet (RAM 0x36A0) et spy_poll() depuis sa tache des touches.
 * Seul l'envoi (RAM 0x1DD2C, r0 = message sans l'octet de longueur, r1 = taille)
 * a son crochet ici. Le journal ML/LOGS/MPU.LOG est reecrit des qu'il y a du
 * nouveau (au plus toutes les 700 ms, tout de suite si spy_urgent est leve).
 */
#include "dryos.h"
#include "patch.h"
#include "bmp.h"

#define SPY_SEND_ADDR   0x1DD2C
#define SPY_SEND_INSTR  0xE92D41F0

#define SPY_MAX   700
#define SPY_BYTES 16

struct spy_rec { uint32_t t; uint8_t dir, len; uint8_t b[SPY_BYTES]; };
static struct spy_rec spy_buf[SPY_MAX];
static volatile int spy_n = 0, spy_lost = 0;
volatile int spy_urgent = 0;

void spy_add(int dir, const uint8_t * m, int len)
{
    /* trafic periodique de l'apercu : ignore */
    int cls = dir ? m[2] : m[1];
    if (cls == 0x09) return;
    if (!dir && m[1] == 0x03 && m[2] == 0x3B) return;
    if (dir && m[2] == 0x06 && (m[3] == 0x26 || m[3] == 0x12)) return;

    int i = spy_n;
    if (i >= SPY_MAX) { spy_lost++; return; }
    spy_buf[i].t = *(volatile uint32_t *) 0xC0242014;
    spy_buf[i].dir = dir;
    spy_buf[i].len = len;
    for (int k = 0; k < len && k < SPY_BYTES; k++) spy_buf[i].b[k] = m[k];
    spy_n = i + 1;
}

static void spy_send_cbr(uint32_t * regs, uint32_t * stack, uint32_t pc)
{
    spy_add(0, (const uint8_t *) regs[0], regs[1]);
}

void spy_install(void)
{
    patch_hook_function(SPY_SEND_ADDR, SPY_SEND_INSTR, spy_send_cbr, "mpu send");
}

static char spy_txt[4096];

static void spy_dump(void)
{
    int n = spy_n, k = 0;
    const char * h = "0123456789ABCDEF";
    FILE * f = FIO_CreateFile("ML/LOGS/MPU.LOG");
    if (!f) return;
    k += snprintf(spy_txt + k, 80, "# mpuspy : %d messages, %d perdus\n", n, spy_lost);
    for (int i = 0; i < n; i++)
    {
        struct spy_rec * r = &spy_buf[i];
        k += snprintf(spy_txt + k, 32, "%8d %s ", (int) r->t, r->dir ? "MPU>" : "CPU>");
        for (int j = 0; j < r->len && j < SPY_BYTES; j++)
        {
            spy_txt[k++] = h[r->b[j] >> 4];
            spy_txt[k++] = h[r->b[j] & 15];
            spy_txt[k++] = ' ';
        }
        if (r->len > SPY_BYTES) { spy_txt[k++] = '.'; spy_txt[k++] = '.'; }
        spy_txt[k++] = '\n';
        if (k > (int) sizeof(spy_txt) - 120) { FIO_WriteFile(f, spy_txt, k); k = 0; }
    }
    if (k) FIO_WriteFile(f, spy_txt, k);
    FIO_CloseFile(f);
}

/* a appeler regulierement depuis une tache */
void spy_poll(void)
{
    static int written = 0, last_ms = 0;
    if (spy_n == written) return;
    int now = get_ms_clock();
    if (!spy_urgent && now - last_ms < 700) return;
    spy_urgent = 0;
    last_ms = now;
    written = spy_n;
    spy_dump();
}
