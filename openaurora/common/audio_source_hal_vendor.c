/* Production audio-source HAL: direct libNDAL3 calls. */
#include "openaurora/audio_source_hal.h"

#include <stdint.h>

#ifdef OA_NO_VENDOR
static int no_ctrl(int op, void *params)
{
    (void)op; (void)params;
    return -1;
}
static int no_select(int path, int id, const void *records)
{
    (void)path; (void)id; (void)records;
    return -1;
}
static int no_set(int item, const void *value, int zero)
{
    (void)item; (void)value; (void)zero;
    return -1;
}
static int no_kitem(int code, const void *value)
{
    (void)code; (void)value;
    return -1;
}
static int no_send(const char *name, void *params, int len)
{
    (void)name; (void)params; (void)len;
    return -1;
}
static int no_dual(int op, void *params)
{
    (void)op; (void)params;
    return -1;
}
static void no_delay(unsigned ms) { (void)ms; }
static int no_alsa(const char *name, int value) { (void)name; (void)value; return -1; }
static int no_spdif_gpio(int on) { (void)on; return -1; }
static int no_audinfo(void) { return -1; }
static const struct oa_audio_source_hal g_hal = {
    no_ctrl, no_select, no_set, no_kitem, no_send, no_dual, no_delay, no_alsa,
    no_spdif_gpio, no_audinfo
};
#else
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <unistd.h>

/* libasound surface used by hal_alsa_set, declared directly: the TV
 * cross toolchain ships no ALSA headers (oa-alsactl borrows the
 * host's via -idirafter, not available to module PIC builds). All
 * handles are opaque; enum values are the stable alsa-lib ones. */
typedef struct snd_ctl snd_ctl_t;
typedef struct snd_ctl_elem_list snd_ctl_elem_list_t;
typedef struct snd_ctl_elem_id snd_ctl_elem_id_t;
typedef struct snd_ctl_elem_info snd_ctl_elem_info_t;
typedef struct snd_ctl_elem_value snd_ctl_elem_value_t;
enum {
    OA_SND_ELEM_BOOLEAN = 1, OA_SND_ELEM_INTEGER = 2,
    OA_SND_ELEM_ENUMERATED = 3
};
extern int snd_ctl_open(snd_ctl_t **ctl, const char *name, int mode);
extern int snd_ctl_close(snd_ctl_t *ctl);
extern int snd_ctl_elem_list_malloc(snd_ctl_elem_list_t **list);
extern void snd_ctl_elem_list_free(snd_ctl_elem_list_t *list);
extern int snd_ctl_elem_list(snd_ctl_t *ctl, snd_ctl_elem_list_t *list);
extern unsigned snd_ctl_elem_list_get_count(const snd_ctl_elem_list_t *list);
extern unsigned snd_ctl_elem_list_get_used(const snd_ctl_elem_list_t *list);
extern int snd_ctl_elem_list_alloc_space(snd_ctl_elem_list_t *list, unsigned count);
extern void snd_ctl_elem_list_set_offset(snd_ctl_elem_list_t *list, unsigned offset);
extern int snd_ctl_elem_list_get_id(const snd_ctl_elem_list_t *list, unsigned n, snd_ctl_elem_id_t *id);
extern int snd_ctl_elem_id_malloc(snd_ctl_elem_id_t **id);
extern void snd_ctl_elem_id_free(snd_ctl_elem_id_t *id);
extern const char *snd_ctl_elem_id_get_name(const snd_ctl_elem_id_t *id);
extern unsigned snd_ctl_elem_id_get_index(const snd_ctl_elem_id_t *id);
extern int snd_ctl_elem_info_malloc(snd_ctl_elem_info_t **info);
extern void snd_ctl_elem_info_free(snd_ctl_elem_info_t *info);
extern void snd_ctl_elem_info_set_id(snd_ctl_elem_info_t *info, const snd_ctl_elem_id_t *id);
extern int snd_ctl_elem_info(snd_ctl_t *ctl, snd_ctl_elem_info_t *info);
extern int snd_ctl_elem_info_get_type(const snd_ctl_elem_info_t *info);
extern unsigned snd_ctl_elem_info_get_count(const snd_ctl_elem_info_t *info);
extern int snd_ctl_elem_value_malloc(snd_ctl_elem_value_t **val);
extern void snd_ctl_elem_value_free(snd_ctl_elem_value_t *val);
extern void snd_ctl_elem_value_set_id(snd_ctl_elem_value_t *val, const snd_ctl_elem_id_t *id);
extern void snd_ctl_elem_value_set_integer(snd_ctl_elem_value_t *val, unsigned k, long v);
extern void snd_ctl_elem_value_set_enumerated(snd_ctl_elem_value_t *val, unsigned k, unsigned v);
extern int snd_ctl_elem_write(snd_ctl_t *ctl, snd_ctl_elem_value_t *val);

extern int Hal_Audio_Ctrl(int op, void *params);
extern int Hal_Audio_EasySelect(int path, int id, const void *records);
extern int Hal_Audio_EasySet(int item, const void *value, int zero);
extern void *Hal_Audio_KItem(int code);
extern int Hal_Audio_SetControl(void *kitem, void *params);
extern int Hal_Audio_Send(const char *name, void *params, int len);
extern int Hal_Audio_DualCmd(int op, void *params);
extern const void *Hal_Audio_Load_AudInfo(int inst);
extern int usleep(unsigned usec);

static int hal_ctrl(int op, void *params) { return Hal_Audio_Ctrl(op, params); }
static int hal_select(int path, int id, const void *records)
{
    return Hal_Audio_EasySelect(path, id, records);
}
static int hal_set(int item, const void *value, int zero)
{
    return Hal_Audio_EasySet(item, value, zero);
}
/* PLAT_AOUT_SetMute builds {code, &value, 0} on the stack and passes it to
 * Hal_Audio_SetControl, which reads the value through param_2+4. KItem maps
 * the code to the control entry (0x43 main speaker, 0x52/0x5b output). */
static int hal_kitem(int code, const void *value)
{
    void *kitem = Hal_Audio_KItem(code);
    if (!kitem)
        return -1;
    uint32_t params[3] = { (uint32_t)code, (uint32_t)(uintptr_t)value, 0 };
    return Hal_Audio_SetControl(kitem, params);
}
static void hal_delay(unsigned ms)
{
    if (ms)
        (void)usleep(ms * 1000u);
}
static int hal_send(const char *name, void *params, int len)
{
    return Hal_Audio_Send(name, params, len);
}
static int hal_dual(int op, void *params)
{
    return Hal_Audio_DualCmd(op, params);
}
/* Direct ALSA write (card 0, index 0 by name), same two-pass
 * enumeration as oa-alsactl: a single snd_ctl_elem_list call leaves
 * used==0 on the TV's ALSA 1.0.29. Opens per call: the connect path
 * runs on select only, never per-frame. */
static int hal_alsa_set(const char *name, int value)
{
    snd_ctl_t *ctl = NULL;
    snd_ctl_elem_list_t *list = NULL;
    snd_ctl_elem_id_t *id = NULL;
    snd_ctl_elem_info_t *info = NULL;
    snd_ctl_elem_value_t *val = NULL;
    int rc = -1;

    (void)setenv("ALSA_CONFIG_PATH", "/vendor/etc/alsa.conf", 0);
    if (snd_ctl_open(&ctl, "hw:0", 0) < 0)
        return -1;
    if (snd_ctl_elem_list_malloc(&list) < 0)
        goto out;
    if (snd_ctl_elem_list(ctl, list) < 0)
        goto out;
    {
        unsigned total = snd_ctl_elem_list_get_count(list);
        if (total && snd_ctl_elem_list_alloc_space(list, total) >= 0) {
            snd_ctl_elem_list_set_offset(list, 0);
            (void)snd_ctl_elem_list(ctl, list);
        }
    }
    if (snd_ctl_elem_id_malloc(&id) < 0)
        goto out;
    {
        unsigned count = snd_ctl_elem_list_get_used(list);
        unsigned i;
        for (i = 0; i < count; i++) {
            const char *nm;
            if (snd_ctl_elem_list_get_id(list, i, id) < 0)
                continue;
            nm = snd_ctl_elem_id_get_name(id);
            if (nm && !strcmp(nm, name) && snd_ctl_elem_id_get_index(id) == 0)
                break;
        }
        if (i >= count)
            goto out;
    }
    if (snd_ctl_elem_info_malloc(&info) < 0 ||
        snd_ctl_elem_value_malloc(&val) < 0)
        goto out;
    snd_ctl_elem_info_set_id(info, id);
    snd_ctl_elem_value_set_id(val, id);
    rc = snd_ctl_elem_info(ctl, info);
    if (rc >= 0) {
        int type = snd_ctl_elem_info_get_type(info);
        unsigned n = snd_ctl_elem_info_get_count(info);
        unsigned i;
        if (type == OA_SND_ELEM_INTEGER ||
            type == OA_SND_ELEM_BOOLEAN) {
            for (i = 0; i < n; i++)
                snd_ctl_elem_value_set_integer(val, i, value);
        } else if (type == OA_SND_ELEM_ENUMERATED) {
            for (i = 0; i < n; i++)
                snd_ctl_elem_value_set_enumerated(val, i, (unsigned)value);
        } else {
            rc = -1;
        }
    }
    if (rc >= 0)
        rc = snd_ctl_elem_write(ctl, val);
out:
    if (val) snd_ctl_elem_value_free(val);
    if (info) snd_ctl_elem_info_free(info);
    if (id) snd_ctl_elem_id_free(id);
    if (list) snd_ctl_elem_list_free(list);
    snd_ctl_close(ctl);
    return rc < 0 ? -1 : 0;
}
extern int Hal_Gpio_PinctrlWrite(int pin, int mode);

/* DEV_GPIO_SetSPDIFOUT (aurora 0x00852ac4): GetDescription(146) — the
 * "SPDIF_OUT" DTS function — then SetAltMode(pin=word0, fun=word1)
 * for on, SetAltMode(pin, 0) + SetDirection(pin, 0) for off. The
 * direction call is Hal_Gpio_Config in the HAL; the pinctrl function
 * select already routes direction, so off writes altmode 0 only. */
static int hal_spdif_gpio(int on)
{
    unsigned char buf[0x88];
    static const char name[] = "SPDIF_OUT";
    int pin, fun, fd, rc;
    memset(buf, 0, sizeof buf);
    *(const char **)(buf + 0x80) = name;
    fd = open("/dev/ntgpio", O_RDWR);
    if (fd < 0)
        return -1;
    rc = ioctl(fd, 0xc088671fUL, buf);
    close(fd);
    if (rc < 0)
        return -1;
    memcpy(&pin, buf, sizeof pin);
    memcpy(&fun, buf + sizeof pin, sizeof fun);
    return Hal_Gpio_PinctrlWrite(pin, on ? fun : 0);
}
/* PLAT_AIN_GetStatus(0, out): Hal_Audio_Load_AudInfo(0), word+8
 * copied to the caller — the live input stream type. */
static int hal_audinfo_format(void)
{
    const int *info = (const int *)Hal_Audio_Load_AudInfo(0);
    return info ? info[2] : -1;
}
static const struct oa_audio_source_hal g_hal = {
    hal_ctrl, hal_select, hal_set, hal_kitem, hal_send, hal_dual, hal_delay,
    hal_alsa_set, hal_spdif_gpio, hal_audinfo_format
};
#endif

const struct oa_audio_source_hal *oa_audio_source_hal(void)
{
    return &g_hal;
}
