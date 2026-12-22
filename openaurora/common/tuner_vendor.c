#include "openaurora/tuner_vendor.h"

#ifndef OA_NO_VENDOR

#include <fcntl.h>
#include <stddef.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include "openaurora/hal_iic.h"
#include "openaurora/lnb_rt5047.h"
#include "openaurora/mxl661_atv.h"
#include "openaurora/mxl661_dev.h"
#include "openaurora/mxl661_rf.h"
#include "openaurora/nim_tune.h"

/* libNDAL3 exports. Hal_Iic_Read/Write return 0 on success;
 * HAL_DEMOD_EXT_DVIF_SetTunerType returns 0 on success. */
extern void Hal_Iic_Init(void);
extern int Hal_Iic_Write(const void *ctx, const void *value, unsigned len,
                         const void *buf);
extern int Hal_Iic_Read(const void *ctx, const void *value, unsigned len,
                        void *buf);
extern int HAL_Demod_Init(int index);
extern int HAL_dvif_open(void);
extern int HAL_DEMOD_EXT_DVIF_SetTunerType(int handle, int type);
/* Linkable NDAL equivalent of the Aurora-only HAL_Demod_User_SetChannel
 * tail. 0 = success. */
extern int HAL_Demod_Set(int frontend, const void *params);
extern int HAL_DEMOD_EXT_SetUnicableIF(int fe, int if_hz);

static int hal_write(const void *ctx, const void *value, unsigned len,
                     const void *buf, void *ud)
{
    (void)ud;
    return Hal_Iic_Write(ctx, value, len, buf);
}

static int hal_read(const void *ctx, const void *value, unsigned len,
                    void *buf, void *ud)
{
    (void)ud;
    return Hal_Iic_Read(ctx, value, len, buf);
}

static const oa_mxl661_hal_ops hal_ops = { hal_write, hal_read, NULL };
static int g_iic_ready;

void oa_tuner_vendor_iic_init(void)
{
    if (g_iic_ready)
        return;
    Hal_Iic_Init();
    g_iic_ready = 1;
}



int oa_tuner_vendor_mxl661_init(uint8_t addr, const oa_mxl661_config *cfg)
{
    oa_mxl661_ops ops = { oa_mxl661_dev_write, oa_mxl661_dev_read, NULL };
    return oa_mxl661_init(&ops, (void *)&hal_ops, addr, cfg);
}

int oa_tuner_vendor_demod_init(void *ud, int index)
{
    (void)ud;
    return HAL_Demod_Init(index);
}

int oa_tuner_vendor_dvif_open(void *ud)
{
    (void)ud;
    return HAL_dvif_open();
}

int oa_tuner_vendor_set_tuner_type(void *ud, int handle, uint32_t type)
{
    (void)ud;
    return HAL_DEMOD_EXT_DVIF_SetTunerType(handle, (int)type);
}

int oa_tuner_vendor_av2018_response(void *ud)
{
    (void)ud;
    /* C_SalTunerAV2018::GetTunerResponse @0x0084d8cc is `return 1`. */
    return 1;
}

/* Novatek GPIO descriptor ioctl used by DEV_GPIO_GetDescription @0x00850c38.
 * The 0x88-byte input/output record carries the 24-byte function name at
 * +0x80; the driver returns the pin at +0x00 and "low"/"high" level strings
 * at +0x20. */
struct ntk_gpio_desc {
    uint32_t pin;
    uint32_t field1;
    char direction[24];
    char level[24];
    char input_level[72];
    const char *name;
    uint32_t pad;
};

#define NTK_GPIO_DESC _IOWR('g', 0x1f, struct ntk_gpio_desc)

_Static_assert(sizeof(struct ntk_gpio_desc) == 0x88,
               "unexpected Novatek GPIO descriptor size");
_Static_assert(NTK_GPIO_DESC == 0xc088671fu,
               "unexpected Novatek GPIO descriptor ioctl");

extern int Hal_Gpio_Init(void);
extern int Hal_Gpio_Write(int pin, int value);

static int lnb_get_en(void *ud, uint32_t *pin, uint32_t *level)
{
    (void)ud;
    int fd = open("/dev/ntgpio", O_RDWR);
    if (fd < 0)
        return -1;
    static const char name[24] = "LNB_EN";
    struct ntk_gpio_desc desc;
    memset(&desc, 0, sizeof desc);
    desc.name = name;
    int rc = ioctl(fd, NTK_GPIO_DESC, &desc);
    close(fd);
    if (rc < 0)
        return 0; /* no LNB_EN description on this board/profile */
    *pin = desc.pin;
    if (!strncmp(desc.level, "high", 4))
        *level = 1;
    else if (!strncmp(desc.level, "low", 3))
        *level = 0;
    else
        return 0;
    return 1;
}

static int lnb_set_level(void *ud, uint32_t pin, uint32_t level)
{
    (void)ud;
    if (level > 1)
        return -1;
    int rc = Hal_Gpio_Init();
    if (rc != 0)
        return -1;
    return Hal_Gpio_Write((int)pin, (int)level) == 0 ? 0 : -1;
}

int oa_tuner_vendor_lnb_init(void *ud)
{
    (void)ud;
    const oa_rt5047_ops ops = { lnb_get_en, lnb_set_level };
    return oa_rt5047_init(&ops, NULL);
}

int oa_tuner_vendor_lnb_off(void)
{
    const oa_rt5047_ops ops = {lnb_get_en, lnb_set_level};

    return oa_rt5047_set_enabled(&ops, NULL, 0);
}

int oa_tuner_vendor_hal_iic_read(const void *ctx, const void *value,
                                 unsigned len, void *buf, void *ud)
{
    (void)ud;
    return Hal_Iic_Read(ctx, value, len, buf);
}

int oa_tuner_vendor_hal_iic_write(const void *ctx, const void *value,
                                  unsigned len, void *buf, void *ud)
{
    (void)ud;
    return Hal_Iic_Write(ctx, value, len, buf);
}

extern int HAL_fe_open(int adapter, int index);
extern int HAL_fe_close(int fe);
extern int HAL_DEMOD_EXT_DeliverConfig(int fe, uint32_t key, const void *data,
                                       int len);
extern int HAL_DEMOD_EXT_SetStandy(int fe, int on);
extern int HAL_Demod_GetStatus(int handle, int index, uint32_t mask, void *buf);

static struct oa_tuner_vendor_tune_ud g_tune_ud = { 0xd, 0 };

static int tune_switch(void *ud, int type)
{
    (void)ud;
    (void)type; /* SAL_DEMOD_TUN_SwhitchTunerType is not exported */
    return 0;
}

static int tune_type(void *ud)
{
    (void)ud;
    return g_tune_ud.tuner_type;
}

static int tune_deliver(void *ud, uint32_t key, const void *data, int len)
{
    (void)ud;
    int index = g_tune_ud.fe_index;
    int fe = HAL_fe_open(0, index);
    if (fe < 0)
        return -1;
    int rc = HAL_DEMOD_EXT_DeliverConfig(fe, key, data, len);
    HAL_fe_close(fe);
    return rc == 0 ? 0 : -1;
}

static int tune_fe_open(void *ud, int index)
{
    (void)ud;
    return HAL_fe_open(0, index);
}

static void tune_fe_close(void *ud, int fe)
{
    (void)ud;
    HAL_fe_close(fe);
}

static int tune_standby(void *ud, int fe, int on)
{
    (void)ud;
    return HAL_DEMOD_EXT_SetStandy(fe, on);
}

static int tune_status(void *ud, int handle, int index, uint32_t mask,
                       void *buf)
{
    (void)ud;
    return HAL_Demod_GetStatus(handle, index, mask, buf);
}

static int tune_rssi(void *ud, int type, uint8_t *rssi)
{
    /* Stock: SAL_DEMOD_TUN_GetRSSI @0x84bad8 gates type<10||type==13,
     * then C_SalTunerMxL661::GetRSSI @0x84d32c =
     * abs((short)SAL_TUNER_MxL661_GetTunerStatus(0x18))/100, and
     * MxL601_GetRSSI @0x882550 computes the status from registers
     * 0xb5/0xb4/0x33/0x34/0x31/0x32. Reproduced register-exact;
     * 1 = success (nim_tune ops convention). */
    uint8_t regb5 = 0, regb4 = 0, r33 = 0, r34 = 0, r31 = 0, r32 = 0;
    int32_t result;
    uint32_t u13;
    int32_t i11, i12;

    (void)ud;
    if (!rssi || (type >= 10 && type != 13))
        return 0;
    if (oa_mxl661_dev_read((void *)&hal_ops, 0xc0, 0xb5, &regb5) != 0 ||
        oa_mxl661_dev_read((void *)&hal_ops, 0xc0, 0xb4, &regb4) != 0 ||
        oa_mxl661_dev_read((void *)&hal_ops, 0xc0, 0x33, &r33) != 0 ||
        oa_mxl661_dev_read((void *)&hal_ops, 0xc0, 0x34, &r34) != 0 ||
        oa_mxl661_dev_read((void *)&hal_ops, 0xc0, 0x31, &r31) != 0 ||
        oa_mxl661_dev_read((void *)&hal_ops, 0xc0, 0x32, &r32) != 0)
        return 0;
    u13 = ((uint32_t)(r34 & 0x1f) << 8) | r33;
    if (u13 < (uint32_t)(regb4 & 0x3f)) {
        *rssi = 0; /* MxL601 early branch leaves status untouched (0) */
        return 1;
    }
    i11 = (int32_t)(u13 - (regb4 & 0x3f)) * ((((int32_t)(regb5 & 7)) * 100 + 2) >> 2);
    i12 = i11 + 0x20;
    if (i12 < 0)
        i12 = i11 + 0x5f;
    result = (int32_t)(((((uint32_t)(r32 & 0x1f) << 8) | r31) * 100u + 0x20u) >> 6) - (i12 >> 6);
    {
        int32_t v = (int16_t)(result & 0xffff);

        if (v < 0)
            v = -v;
        *rssi = (uint8_t)(v / 100);
    }
    return 1;
}

static void tune_sleep(void *ud, unsigned ms)
{
    (void)ud;
    usleep((useconds_t)ms * 1000u);
}

static int tune_program(void *ud, const struct oa_nim_tune_channel *ch)
{
    (void)ud;
    oa_mxl661_ops mops = { oa_mxl661_dev_write, oa_mxl661_dev_read, tune_sleep };
    struct oa_mxl661_rf_params p = {
        ch->freq_hz, ch->standard, ch->bandwidth, ch->if_khz, 0
    };

    if (ch->standard == 6)
        return oa_mxl661_tune_dvbc(&mops, (void *)&hal_ops, 0xc0, &p) == 0 ? 0 : -1;
    return oa_mxl661_tune_dvbt(&mops, (void *)&hal_ops, 0xc0, &p) == 0 ? 0 : -1;
}

/* AV2018 satellite tuner (stock C_SalTunerAV2018 / AV2018_S2_* in
 * aurora.elf): register shadow + I2C block writes via Hal_Iic_Write
 * (HAL_TUNER_DVBS_Write equivalent), slave probe 0xc4 then 0xc6. */
static uint8_t g_av_addr;
static int g_av_inited;
static uint8_t g_av_shadow[42];

static int av2018_write(uint8_t reg, const uint8_t *buf, unsigned len)
{
    const oa_hal_iic_ctx ctx = {0, g_av_addr, 1, 0, OA_HAL_IIC_TIMEOUT_TUNER, 0};
    uint8_t r = reg;

    return Hal_Iic_Write(&ctx, &r, len, buf) == 0 ? 0 : -1;
}

static void av2018_init_writes(void)
{
    (void)av2018_write(0, g_av_shadow, 12);
    (void)av2018_write(0, g_av_shadow, 3);
    (void)av2018_write(13, g_av_shadow + 13, 12);
    (void)av2018_write(25, g_av_shadow + 25, 11);
    (void)av2018_write(36, g_av_shadow + 36, 6);
    (void)av2018_write(12, g_av_shadow + 12, 1);
}

static int av2018_init(void)
{
    static const uint8_t init_shadow[42] = {
        0x38, 0x00, 0x00, 0x50, 0x1f, 0xa3, 0xfd, 0x58, 0x0e, 0x82, 0x88, 0xb4, 0xd6, 0x40,
        0x94, 0x4a, 0x66, 0x40, 0x80, 0x2b, 0x6a, 0x50, 0x91, 0x27, 0x8f, 0xcc, 0x21, 0x10,
        0x80, 0xee, 0xf5, 0x7f, 0x4a, 0x9b, 0xe0, 0xe0, 0x36, 0x00, 0xab, 0x97, 0xc5, 0xa8,
    };

    memcpy(g_av_shadow, init_shadow, sizeof init_shadow);
    /* AutoConfigSlaveID: probe-write the reg0 block at 0xc4, else 0xc6. */
    g_av_addr = 0xc4;
    if (av2018_write(0, g_av_shadow, 12) != 0) {
        g_av_addr = 0xc6;
        (void)av2018_write(0, g_av_shadow, 12);
    }
    av2018_init_writes();
    tune_sleep(NULL, 100);
    av2018_init_writes();
    tune_sleep(NULL, 4);
    g_av_inited = 1;
    return 0;
}

static int av2018_program(uint32_t freq_hz, uint32_t if_khz)
{
    uint32_t freq_khz = freq_hz / 1000u;
    uint32_t n = (uint32_t)(((uint64_t)(freq_khz * 0x20000u) * 0x12f684bdbULL >> 33) & 0x1fffffu);
    uint32_t band = (freq_khz + 13u) / 27u;
    uint8_t gain;
    static const uint8_t reg5_val = 0xdd;
    static const uint8_t reg37_val = 0xfd;

    if (!g_av_inited)
        (void)av2018_init();
    if (band > 0xff)
        band = 0xff;
    if (!if_khz)
        gain = 0xb5;
    else if (if_khz >= 34500u && if_khz < 45000u)
        gain = 0xa9;
    else if (if_khz >= 32000u && if_khz < 34500u)
        gain = 0x9c;
    else if (if_khz >= 27000u && if_khz < 32000u)
        gain = 0x90;
    else if (if_khz >= 26000u && if_khz < 27000u)
        gain = 0x84;
    else if (if_khz >= 24000u && if_khz < 26000u)
        gain = 0x78;
    else if (if_khz >= 21000u && if_khz < 24000u)
        gain = 0x6c;
    else if (if_khz >= 18052u && if_khz < 20572u)
        gain = 0x60;
    else if (if_khz >= 17000u && if_khz < 18500u)
        gain = 0x54;
    else if (if_khz >= 13000u && if_khz < 17000u)
        gain = 0x48;
    else if (if_khz >= 10000u && if_khz < 13000u)
        gain = 0x3c;
    else if (if_khz >= 45000u)
        gain = 0xb5;
    else
        gain = 0x30;
    g_av_shadow[0] = (uint8_t)band;
    g_av_shadow[1] = (uint8_t)(n >> 13);
    g_av_shadow[2] = (uint8_t)(n >> 5);
    g_av_shadow[3] = (uint8_t)(((n >> 4) << 7) | 0x50);
    g_av_shadow[5] = gain;
    (void)av2018_write(0, g_av_shadow, 4);
    (void)av2018_write(0, g_av_shadow, 4);
    tune_sleep(NULL, 4);
    (void)av2018_write(5, &reg5_val, 1);
    (void)av2018_write(37, &reg37_val, 1);
    tune_sleep(NULL, 4);
    return 0;
}

/* Linkable reproduction of the Aurora-only HAL_Demod_User_SetChannel body for
 * DVB-T (signal type 2):
 *   1. FUN_0086aab0's SAL_DEMOD_TUN_ProgramTuner call, using our recovered
 *      MxL661 DVB-T sequence (the record's standard type is 2 -> SAL 6 ->
 *      MxL661 standard 8);
 *   2. the same 0x54-byte HAL_Demod_Set parameter block built by FUN_0086aab0
 *      for its DVB-T/default case.
 * HAL_Demod_User_Initialize and HAL_Demod_User_SetChannel themselves live
 * only in aurora.elf (not libNDAL3/EX), so a replacement process cannot link
 * them; every linkable input they consume is reproduced here. */
static int tune_set_channel(void *ud, int signal_type,
                            const struct oa_nim_raw_channel *record)
{
    (void)ud;
    if (signal_type == 1) {
        /* Satellite: FUN_0086aab0 case 1 — AV2018 program, optional
         * UnicableIF via fe_open/SetUnicableIF/fe_close, then the
         * 0x14 demod block. */
        struct oa_nim_dvbs_setup setup;

        if (oa_nim_raw_channel_setup_dvbs(record, &setup) != 0)
            return -1;
        oa_tuner_vendor_iic_init();
        if (av2018_program(setup.freq_hz, setup.if_khz) != 0)
            return -1;
        if (setup.unicable_if_hz) {
            int fe = HAL_fe_open(0, 0);

            if (fe >= 0) {
                (void)HAL_DEMOD_EXT_SetUnicableIF(fe, (int)setup.unicable_if_hz);
                HAL_fe_close(fe);
            }
        }
        return HAL_Demod_Set(0, setup.demod) == 0 ? 0 : -1;
    }
    if (signal_type == 3) {
        /* DVB-C: FUN_0086aab0 case 3 (covert modulation word0,
         * validated symrate word3) over the MXL661 cable tail. */
        struct oa_nim_dvbc_setup setup;

        if (oa_nim_raw_channel_setup_dvbc(record, &setup) != 0)
            return -1;
        oa_tuner_vendor_iic_init();
        {
            oa_mxl661_ops mops = {oa_mxl661_dev_write, oa_mxl661_dev_read, tune_sleep};
            struct oa_mxl661_rf_params p = {.freq_hz = setup.freq_hz,
                                            .standard = setup.standard,
                                            .bandwidth = 0,
                                            .if_khz = setup.if_khz,
                                            .start = 0};

            if (oa_mxl661_tune_dvbc(&mops, (void *)&hal_ops, 0xc0, &p) != 0)
                return -1;
        }
        return HAL_Demod_Set(0, setup.demod) == 0 ? 0 : -1;
    }
    if (signal_type != 2)
        return -1;
    struct oa_nim_dvbt_setup setup;
    if (oa_nim_raw_channel_setup_dvbt(record, &setup) != 0)
        return -1;

    oa_tuner_vendor_iic_init();
    oa_mxl661_ops mops = { oa_mxl661_dev_write, oa_mxl661_dev_read, tune_sleep };
    struct oa_mxl661_rf_params p = {
        .freq_hz = setup.freq_hz,
        .standard = setup.standard,
        .bandwidth = setup.bandwidth,
        .if_khz = setup.if_khz,
        .start = 0
    };
    if (oa_mxl661_tune_dvbt(&mops, (void *)&hal_ops, 0xc0, &p) != 0)
        return -1;
    return HAL_Demod_Set(0, setup.demod) == 0 ? 0 : -1;
}

static int tune_program_atv(void *ud,
                            const struct oa_mxl661_analog_params *params,
                            const struct oa_mxl661_atv_tables *tables)
{
    (void)ud;
    if (!params || !tables)
        return -1;
    oa_mxl661_ops mops = { oa_mxl661_dev_write, oa_mxl661_dev_read, tune_sleep };
    return oa_mxl661_tune_analog(&mops, (void *)&hal_ops, 0xc0, params,
                                 tables) == 0 ? 0 : -1;
}

static int tune_atv_status(void *ud, int path, uint8_t *locked)
{
    (void)ud;
    if (!locked || (path != 1 && path != 2 && path != 3))
        return -1;
    uint8_t reg = path == 3 ? 0x2c : 0x2b;
    uint8_t value = 0;
    if (oa_mxl661_dev_read((void *)&hal_ops, 0xc0, reg, &value) != 0)
        return -1;
    return oa_mxl661_atv_status_lock(path, value, locked) ? 0 : -1;
}

static const struct oa_nim_tune_ops vendor_tune_ops = {
    tune_switch, tune_type, tune_deliver, tune_fe_open, tune_fe_close,
    tune_standby, tune_status, tune_rssi, tune_program, tune_set_channel,
    tune_program_atv, tune_atv_status
};

const struct oa_nim_tune_ops *oa_tuner_vendor_tune_ops(void)
{
    return &vendor_tune_ops;
}

#endif /* !OA_NO_VENDOR */
