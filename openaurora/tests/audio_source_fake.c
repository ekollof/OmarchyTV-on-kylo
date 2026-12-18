/* Host fake for oa_audio_source_hal. Records the raw HAL calls in order and
 * resolves the EasySelect record name the same way the vendor HAL would. */
#include <stdint.h>
#include <string.h>

#include "audio_source_fake.h"
#include "openaurora/audio_source_hal.h"

struct rec {
    int id;
    char name[0x28];
};

static struct audio_fake_event g_ev[128];
static int g_n;

static void rec(int kind, int a, int b, int c, int d, int e, const char *name)
{
    if (g_n >= (int)(sizeof g_ev / sizeof g_ev[0]))
        return;
    g_ev[g_n++] = (struct audio_fake_event){ kind, a, b, c, d, e, name };
}

void audio_fake_reset(void) { g_n = 0; }
int audio_fake_count(void) { return g_n; }
const struct audio_fake_event *audio_fake_at(int index)
{
    return index >= 0 && index < g_n ? &g_ev[index] : NULL;
}

static const char *lookup(const struct rec *t, int id)
{
    for (int i = 0; i < 16; i++) {
        if (t[i].id == id && t[i].name[0])
            return t[i].name;
    }
    return "";
}

static int f_ctrl(int op, void *params)
{
    const uint32_t *w = params;
    rec(AF_CTRL, op, (int)w[0], (int)w[1], (int)w[2], (int)w[3], NULL);
    return 0;
}
static int f_select(int path, int id, const void *records)
{
    const struct rec *t = records;
    rec(AF_SELECT, path, id, 0, 0, 0, t ? lookup(t, id) : "");
    return 0;
}
static int f_set(int item, const void *value, int zero)
{
    rec(AF_SET, item, value ? *(const int *)value : -1, zero, 0, 0, NULL);
    return 0;
}
static int f_kitem(int code, const void *value)
{
    rec(AF_KITEM, code, value ? *(const int *)value : -1, 0, 0, 0, NULL);
    return 0;
}
static void f_delay(unsigned ms) { rec(AF_DELAY, (int)ms, 0, 0, 0, 0, NULL); }
static int f_send(const char *name, void *params, int len)
{
    const int *p = params;
    int d = 0;
    /* AQuality post struct carries 32-bit block pointers (vendor ABI);
     * on the 64-bit host they truncate, so validate struct consistency
     * (post[0]==post[10], post[1]==0x18a0) instead of dereferencing. */
    if (name && !strcmp(name, "AQuality") && len == 0x38 && p &&
        p[0] == p[10] && p[1] == 0x18a0)
        d = 1;
    rec(AF_SEND, p ? p[0] : -1, p ? p[1] : -1, len, d, 0, name);
    return 0;
}
static int f_dual(int op, void *params)
{
    const int *p = params;
    rec(AF_DUAL, op, p ? p[0] : -1, p ? p[1] : -1, 0, 0, NULL);
    return 0;
}

static int f_alsa(const char *name, int value)
{
    rec(AF_ALSA, value, 0, 0, 0, 0, name);
    return 0;
}

static int f_spdif_gpio(int on)
{
    rec(AF_SPDIF_GPIO, on, 0, 0, 0, 0, NULL);
    return 0;
}

static int g_audinfo_format = -1;
void audio_fake_set_audinfo_format(int v) { g_audinfo_format = v; }
static int f_audinfo_format(void) { return g_audinfo_format; }

static const struct oa_audio_source_hal g_fake = {
    f_ctrl, f_select, f_set, f_kitem, f_send, f_dual, f_delay, f_alsa,
    f_spdif_gpio, f_audinfo_format
};

const struct oa_audio_source_hal *oa_audio_source_hal(void)
{
    return &g_fake;
}
