/*
 * mod_audio_source — recovered ICE_AudioStart external-source branch.
 *
 * Firmware chain (AUDIO-SOURCE-TRANSPORT-2026-11-09):
 *   DvbAudioPlayer::startNonDVBAudio
 *     -> IceAudioIF vtable +0x20 -> ICE_AudioStart 0x007e2114
 *     -> PLAT_VAUD_SetSoftMute / PLAT_AOUT_SpeakerConnect /
 *        PLAT_AIN_Connect / PLAT_AIN_Enable / PLAT_AOUT_Connect /
 *        PLAT_AOUT_SetMute
 *
 * The PLAT functions are aurora-internal; only the Hal_Audio_* calls are
 * exported. This module mirrors the PLAT state machines and calls the HAL
 * through oa_audio_source_hal(). It is gated by audio.source_enable (0).
 *
 * Recovered details:
 *   - source table 0x012d818c (56 ints), indexed by ICE_DeviceSource;
 *   - PLAT_AIN_Connect(in, src, 0): for src class 0x800 -> Hal_Audio_Ctrl(0x2a,
 *     {0xfff,1}) + {0x802,0} + plat_adec_connect(0,2) for 0x801..0x804; for
 *     class 0x100 -> Hal_Audio_EasySelect(1,1,&atv_on); then
 *     plat_audio_connect(in,src) -> EasySelect(5/8, target, &easy_table);
 *   - plat_adec_connect(0,2) -> the five EasySelect calls below;
 *   - PLAT_AOUT_SetMute(0,0) -> Hal_Audio_KItem(0x52) + SetControl;
 *   - PLAT_VAUD_SetSoftMute(1,1) -> speaker mutes 0..3 via KItem(0x43) /
 *     EasySet(0x46/0x4e/0x4b), using the stock speaker types 0..3.
 *
 * Not ported (deliberately, see the report): the sound-output/HP detection
 * policy (PLAT_VAUD_SwitchHP), foreground/scart routing, speaker main gain
 * and the full PLAT_AOUT/PLAT_AIN tables. The source list is device-source
 * based; mapping a video source type to an ICE_DeviceSource still needs the
 * ExternalAVSourceManager table.
 */
#include <errno.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "openaurora/audio_curve.h"
#include "openaurora/audio_source_hal.h"
#include "openaurora/events.h"
#include "openaurora/module.h"
#include "openaurora/services.h"

struct rec {
    int id;
    char name[0x28];
};

/* All record tables passed to EasySelect are 16 entries so the host fake can
 * scan them without knowing the vendor's table extent. The real tables are
 * searched until the id matches; padding with id 0/empty name only affects
 * lookups that the vendor also would not find (e.g. dec0_open id 2). */
static const struct rec g_adc_on_tab[16] = { { 1, "adc on" } };
static const struct rec g_atv_on_tab[16] = { { 1, "atv on" } };
static const struct rec g_hdmirx_on_tab[16] = { { 1, "hdmirx audio on" } };
/* dec0 control tab @0x01772acc (vendor plat_adec_connect/plat_adec_start
 * use ids 1=open, 2=start; pause/stop follow in the vendor table). */
static const struct rec g_dec0_open_tab[16] = {
    { 1, "dec0 open" }, { 2, "dec0 start" }, { 5, "dec0 pause" },
    { 3, "dec0 stop" }
};
/* SPDIF datatype tab @0x017694e0 (PLAT_AOUT_SetSpeakerDataType id=3:
 * EasySelect(0x1b, datatype==5 ? 2 : 1)). Entries 6..8 are the copy-
 * protection names the vendor table continues with. */
static const struct rec g_spdif_datatype_tab[16] = {
    { 4, "NEO ES DTS" }, { 3, "ES DTS" }, { 2, "ES DolbyDigital" },
    { 1, "PCM" }, { 5, "ES AAC" }, { 7, "ES DDPlus" },
    { 0, "SPDIF_CP_NONE" }, { 1, "SPDIF_CP_ONCE" }, { 2, "SPDIF_CP_NEVER" }
};
static const struct rec g_decoder0_tab[16] = { { 0, "decoder0" } };

/* EasySelect record table at 0x01773180, first 16 entries; the HAL matches
 * the id and compares the record name with the ALSA control name. */
static const struct rec g_easy_table[16] = {
    { 0x0201, "DTV DEC0" },
    { 0x0202, "DTV DEC1" },
    { 0x0801, "HDMI ES" },
    { 0x0801, "HDMI PCM" },
    { 0x0501, "LineIn/Composite" },
    { 0x1501, "SCART" },
    { 0x0101, "ATV" },
    { 0x1200, "MM" },
    { 0x0801, "HDMI" },
    { 0x1100, "PCM" },
    { 0x1900, "I2S" },
    { 0x0301, "AV" },
    { 0x0701, "DVI" },
    { 0x0601, "VGA" },
    { 0x1800, "SPDIF" },
    { 0x7fff, "None" },
};

/* source table 0x012d818c, 56 entries */
static const int g_ain_source[56] = {
    0x201, 0x202, 0x7fff, 0x7fff, 0x7fff, 0x7fff, 0x7fff, 0x7fff,
    0x101, 0x102, 0x201, 0x1200, 0x1201, 0x201, 0x7fff, 0x7fff,
    0x7fff, 0x7fff, 0x7fff, 0x7fff, 0x7fff, 0x7fff, 0x7fff, 0x7fff,
    0x7fff, 0x7fff, 0x7fff, 0x7fff, 0x7fff, 0x7fff, 0x7fff, 0x7fff,
    0x7fff, 0x7fff, 0x1501, 0x301, 0x601, 0x801, 0x802, 0x803,
    0x804, 0x301, 0x7fff, 0x7fff, 0x7fff, 0x7fff, 0x7fff, 0x7fff,
    0x7fff, 0x7fff, 0x7fff, 0x7fff, 0x1800, 0x7fff, 0x7fff, 0x201,
};

#define SPK_COUNT 9

struct ctx {
    const oa_host_api *api;
    const struct oa_audio_source_hal *h;
    int enabled;
    int current;
    int soft_last;
    int mute_mask;       /* DAT_0197f99c, stock 0 */
    int ain_id[2];       /* *puVar3, stock 0 */
    int ain_src[2];
    int aout_in[3];
    int spk_out[SPK_COUNT];
    int spk_type[SPK_COUNT];
    int spk_port[SPK_COUNT]; /* AOUT record type @+0x28 (SetPathConfig port) */
    int spk_found[SPK_COUNT];
    int spk_mute[SPK_COUNT];
    int ice_vol[2];   /* ICE table @0x18e9e10 vol32 per channel (DB defaults) */
    int ice_bal[2];   /* ICE table bal16 per channel (DB 0 = center) */
    int pair4;        /* handler pair word4 @0x175d8ec: 1 until AudioStart clears it */
    int lineout_finished; /* gb8LineOutFronHeadPhoneFinished @0x18e9e08 */
    int lineout_on;       /* gb8LineOutFronHeadPhone @0x18e9e04 */
    int lineout_force;    /* gb8ForceSet @0x18e9e00 (SetSoundOutputMode sets it) */
    int hp_vol_char;      /* byte @0x18e9e40: last-set headphone volume */
    int aout_vol[SPK_COUNT]; /* stored AOUT L volume per speaker */
    unsigned adc_delay_ms;
    int sound_output;
    int amp_init_cfg;   /* audio.source.amp_init: submit amp init on first select */
    int amp_init_done;
    int output_connect; /* audio.source.output_connect: ALSA connect + dec0 start on select */
    int spdif_vol;      /* audio.source.spdif_volume (stock ICE default 100) */
    int ep_plugged;
    int unmute;          /* mirror _ice_AudioSwitchPath2MM's SetSoftMute(0,1) */
    int spk_map0;
    int spk_map1;
    int ain_ready;
    int ain_handle;
    int path_src;
    int path_port;
    int vaud_ready;
    oa_audio_curve vol_curve;
    uint8_t pp[0x18a0];
    uint8_t pp_work[0x18a0];
    int pp_loaded;
    uint32_t earphone_sub;
};

static struct ctx *g_ctx;

static int is_adc_source(int src)
{
    if (src < 0x22 || src > 0x29)
        return 0;
    return (1 << (src - 0x22)) & 0x87;
}

static int ctrl_words(struct ctx *c, int op, int w0, int w1, int w2, int w3)
{
    if (!c->h->audio_ctrl)
        return -1;
    uint32_t params[0x38 / 4];
    memset(params, 0, sizeof params);
    params[0] = (uint32_t)w0;
    params[1] = (uint32_t)w1;
    params[2] = (uint32_t)w2;
    params[3] = (uint32_t)w3;
    return c->h->audio_ctrl(op, params);
}
static int ctrl_pip(struct ctx *c, int code, int value)
{
    return ctrl_words(c, 0x2a, code, value, 0, 0);
}

/* PLAT_AIN_Init/Open from PLAT_INI_Init/ICE_AudioOpen. The vendor runs this
 * at boot; the service runs it lazily before the first source. PLAT_AIN_Open
 * stores a software handle, not an fd. */
static void ain_init(struct ctx *c)
{
    (void)ctrl_words(c, 0x11, 1, 0, 0, 0);
    (void)ctrl_words(c, 0x40, 0, 0, 0, 0);
    (void)ctrl_words(c, 0x1e, 1, 0, 0, 0);
    c->ain_handle = 0x12345678;
    c->ain_ready = 1;
    c->api->log(c->api->priv, OA_LOG_INFO,
                "audio source: AIN init (0x11/0x40/0x1e, handle 0x12345678)");
}

static int cfg_int(struct ctx *c, const char *key, int def);

/* PLAT_VAUD_InitAQSetting -> PLAT_VAUD_SetVolumeTable: the 101-entry AQ curve
 * is sent with Hal_Audio_Ctrl(0x2e,{0,table,101}) and then Ctrl(0x3e,{0}).
 * The existing audio_curve parser decodes the same AQ.bin layout. */
static int load_aq(struct ctx *c)
{
    const char *path = c->api->config_get(c->api->priv, "audio.source.aq",
                                          "/conf/AQ.bin");
    FILE *f = fopen(path, "rb");
    if (!f)
        return -1;
    uint8_t buf[OA_AUDIO_AQ_SIZE];
    size_t n = fread(buf, 1, sizeof buf, f);
    fclose(f);
    if (n != sizeof buf)
        return -1;
    int profile = cfg_int(c, "audio.source.aq_profile", 0);
    return oa_audio_curve_from_aq(&c->vol_curve, buf, n, profile);
}

/* PLAT_AOUT_SetPostParams: Hal_Audio_Send("AQuality", {block,0x18a0,...}).
 * Only used when audio.source.pp_blob names a 0x18a0-byte stock-initialized
 * block; the InitPPParams derivation is not ported. */
static int load_pp(struct ctx *c)
{
    const char *path = c->api->config_get(c->api->priv,
                                          "audio.source.pp_blob", "");
    if (!path || !*path)
        return -1;
    FILE *f = fopen(path, "rb");
    if (!f)
        return -1;
    size_t n = fread(c->pp, 1, sizeof c->pp, f);
    fclose(f);
    if (n != sizeof c->pp)
        return -1;
    c->pp_loaded = 1;
    return 0;
}

/* PLAT_VAUD_Init from ICE_AudioInit: Ctrl 0x37 and 0x1e with zeroed 0x38
 * payloads, then DualCmd 0x4a. The AQ volume table follows; the AQ/PP
 * post-param tables (EQ/AVL) are not ported. */
static void vaud_init(struct ctx *c)
{
    (void)ctrl_words(c, 0x37, 0, 0, 0, 0);
    (void)ctrl_words(c, 0x1e, 0, 0, 0, 0);
    uint32_t params[0x38 / 4];
    memset(params, 0, sizeof params);
    int rc = c->h->audio_dual_cmd ? c->h->audio_dual_cmd(0x4a, params) : -1;
    int aq = load_aq(c);
    if (aq == 0) {
        (void)ctrl_words(c, 0x2e, 0, (int)(uintptr_t)c->vol_curve.points, 101, 0);
        (void)ctrl_words(c, 0x3e, 0, 0, 0, 0);
    }
    int pp = load_pp(c);
    if (pp == 0) {
        uint32_t post[0x38 / 4];
        memset(post, 0, sizeof post);
        post[0] = (uint32_t)(uintptr_t)c->pp;
        post[1] = 0x18a0;
        post[2] = 0; /* u32MuteFrame */
        post[10] = (uint32_t)(uintptr_t)c->pp;
        post[11] = 0;
        if (c->h->audio_send)
            (void)c->h->audio_send("AQuality", post, 0x38);
    }
    /* ICE_AudioInit: PLAT_AOUT_SetSpeakerMixGain(0,0x8000), speaker id 0
     * from the firmware table 0x0136c768. */
    (void)ctrl_words(c, 0x3c, 0, -1, 0x8000, 0);
    (void)ctrl_words(c, 0x3d, 0, -1, -1, 0);
    c->vaud_ready = 1;
    c->api->log(c->api->priv, OA_LOG_INFO,
                "audio source: VAUD init (0x37/0x1e/0x4a rc %d, AQ %s, PP %s)",
                rc, aq == 0 ? "loaded" : "unavailable",
                pp == 0 ? "sent" : "unavailable");
}

/* PLAT_AIN_SetPathConfig(source, port): Hal_Audio_Send("MuxInput",
 * {source, port}, 0x38). Ports are the PLAT_VAUD_Init pairs for the sources
 * this service uses; 0x7fff is a no-op in the vendor. */
static int ain_path_port(int src)
{
    switch (src) {
    case 0x101: return 8;
    case 0x201: case 0x801: case 0x802: case 0x1100: case 0x1900:
    case 0x1800: return 0;
    case 0x1501: return 2;
    case 0x601: return 3;
    case 0x301: case 0x302: return 1;
    default: return 0;
    }
}
static int ain_path_config(struct ctx *c, int src)
{
    if (src == 0x7fff)
        return 0;
    int port = ain_path_port(src);
    if (c->path_src == src && c->path_port == port)
        return 0;
    uint32_t params[0x38 / 4];
    memset(params, 0, sizeof params);
    params[0] = (uint32_t)src;
    params[1] = (uint32_t)port;
    int rc = c->h->audio_send ? c->h->audio_send("MuxInput", params, 0x38) : -1;
    c->path_src = src;
    c->path_port = port;
    c->api->log(c->api->priv, OA_LOG_INFO,
                "audio source: MuxInput 0x%x port %d (rc %d)", src, port, rc);
    return rc;
}

static int speaker_mute(struct ctx *c, int spk, int mask)
{
    if (spk < 0 || spk >= SPK_COUNT || !c->spk_found[spk])
        return -1;
    c->spk_mute[spk] = mask ? 1 : 0;
    int value = mask ? 1 : 0;
    switch (c->spk_type[spk]) {
    case 0:
        return c->h->kitem_set ? c->h->kitem_set(0x43, &value) : -1;
    case 1:
        return c->h->easy_set ? c->h->easy_set(0x46, &value, 0) : -1;
    case 2:
        return c->h->easy_set ? c->h->easy_set(0x4e, &value, 0) : -1;
    case 3:
        return c->h->easy_set ? c->h->easy_set(0x4b, &value, 0) : -1;
    default:
        return -1;
    }
}

/* PLAT_AOUT_SetSpeakerHWMute @0x888fe0: Hal_Audio_Ctrl(0x35,{devId,hw})
 * when the speaker is found and connected (outUnit < 3). devId is the
 * record word[2], initialized to the speaker index by PLAT_AOUT_Init
 * and never overwritten. Our spk_out[] < 3 means connected (select_path
 * connects speaker 0 to output 0; init state 0x7fff = unconnected). */
static int speaker_hw_mute(struct ctx *c, int spk, int hw)
{
    if (spk < 0 || spk >= SPK_COUNT || !c->spk_found[spk])
        return -1;
    if (c->spk_out[spk] >= 3)
        return -1;
    return ctrl_words(c, 0x35, spk, hw ? 1 : 0, 0, 0);
}

/* PLAT_AOUT_SetSpeakerDataType @0x88a620 (id<3 and id==3 datatype
 * branches; the id==3 EasySelect table is not modelled yet). */
static int speaker_data_type(struct ctx *c, int spk, int datatype)
{
    static const int ctrl15_table[9] = { 0, 4, 1, 3, 8, 256, 257, 258, 259 };
    if (spk < 0 || spk >= SPK_COUNT || !c->spk_found[spk])
        return -1;
    if (spk == 3) {
        /* PLAT_AOUT_SetSpeakerDataType(3, dt): EasySelect(0x1b,
         * dt==5 ? 2 : 1, DAT_017694e0). */
        if (!c->h->easy_select)
            return -1;
        return c->h->easy_select(0x1b, datatype == 5 ? 2 : 1,
                                 g_spdif_datatype_tab);
    }
    if (datatype < 2)
        return ctrl_words(c, 0x15, ctrl15_table[spk], 0, 0, 0);
    if (datatype == 5 || datatype > 6)
        return -1;
    int port = c->spk_port[spk];
    if (port < 1 || port > 6)
        return -1;
    int word0 = (port - 1) % 3;
    int word1 = datatype == 3 ? 1 : datatype == 6 ? 7 : 3;
    return ctrl_words(c, 0x2f, word0, word1, 0, 0);
}

/* PLAT_VAUD_SetSoftMute + FUN_008d11f0: the stock DAT_0176da40/da00/da6c
 * speaker ids are 0/1/2 and the fourth is 3; DAT_0197f99c (the output-mute
 * mask) is 0 on this set. */
static int soft_mute(struct ctx *c, int mask, int second)
{
    if (mask == c->soft_last && second == 0)
        return 1;
    if (second <= mask || c->soft_last == 0)
        (void)speaker_mute(c, 0, c->soft_last | mask);
    if (mask & c->mute_mask) {
        int value = 0;
        if (c->h->kitem_set)
            (void)c->h->kitem_set(c->aout_in[0] == 0 ? 0x52 : 0x5b, &value);
    }
    if (second != 0) {
        (void)speaker_mute(c, 1, c->soft_last | mask);
        (void)speaker_mute(c, 2, c->soft_last | mask);
        (void)speaker_mute(c, 3, c->soft_last | mask);
    }
    if (second == 0)
        c->soft_last = mask;
    return 1;
}

static int aout_mute(struct ctx *c, int out, int mute)
{
    if (out < 0 || out > 2 || !c->h->kitem_set)
        return -1;
    int code = c->aout_in[out] == 0 ? 0x52 : 0x5b;
    int value = mute ? 1 : 0;
    return c->h->kitem_set(code, &value);
}

/* plat_adec_connect(0, 2): recovered EasySelect chain. */
static int adec_connect(struct ctx *c, int dec, int input_type)
{
    if (!c->h->easy_select || dec != 0 || input_type != 2)
        return -1;
    (void)c->h->easy_select(0, 1, g_adc_on_tab);
    (void)c->h->easy_select(2, 0, g_decoder0_tab);
    (void)c->h->easy_select(3, 1, g_hdmirx_on_tab);
    (void)c->h->easy_select(0x32, 1, g_dec0_open_tab);
    (void)c->h->easy_select(0x32, input_type, g_dec0_open_tab);
    return 0;
}

/* plat_audio_connect(in, src): path 5 for input 0, 8 otherwise; target is
 * 0x801 for the HDMI class, 0x1200 for the MM class, else src. */
static int audio_connect(struct ctx *c, int in, int src)
{
    if (!c->h->easy_select)
        return -1;
    int target = src;
    if (src & 0x800)
        target = 0x801;
    else if ((src & 0x1200) == 0x1200)
        target = 0x1200;
    int path = in == 0 ? 5 : 8;
    return c->h->easy_select(path, target, g_easy_table);
}

/* PLAT_AIN_Connect(in, src, 0). */
static int ain_connect(struct ctx *c, int in, int src, int unused)
{
    (void)unused;
    if (src == 0x7fff || in < 0 || in > 1)
        return -1;
    if (c->ain_src[in] == src)
        return 0;
    c->ain_src[in] = src;
    if ((src & 0xf00) == 0x800) {
        (void)ctrl_pip(c, 0xfff, 1);
        (void)ctrl_pip(c, 0x802, 0);
        if ((unsigned)(src - 0x801) < 4)
            (void)adec_connect(c, 0, 2);
    } else if ((unsigned)(src - 0x801) < 4) {
        (void)adec_connect(c, 0, 2);
    } else if ((src & 0xf00) == 0x100) {
        if (c->h->easy_select)
            (void)c->h->easy_select(1, 1, g_atv_on_tab);
    }
    return audio_connect(c, in, src);
}

/* PLAT_VAUD_SwitchHP's stock speaker configuration branch. Table values are
 * PLAT profile state read from the running stock process (0x0198128c, 5
 * records of four bytes). SetSpeakerDACCICGain loops spin 0..8 for each of
 * the two gain types; FUN_008d0dc4(p) is Ctrl(0x2b,{p^1}). */
static const int g_hp_gain[5][4] = {
    { 0x12, 0x02, 0x36, 0x00 },
    { 0x0f, 0x01, 0x34, 0x00 },
    { 0x08, 0x00, 0x3b, 0x00 },
    { 0x0f, 0x01, 0x34, 0x00 },
    { 0x08, 0x00, 0x3b, 0x00 },
};

/* _ice_Sound_Control_GetSoundOutput + DEV_GPIO_EP_IsPlugIn policy from
 * ICE_AudioStart 0x007e23b6..0x007e2450. Stock values: sound output 1,
 * EP not plugged -> mode 3. */
static int hp_mode(struct ctx *c)
{
    if (c->sound_output == 3)
        return c->ep_plugged ? 1 : 0;
    if (c->sound_output == 4)
        return 2;
    if (c->sound_output == 0 && !c->ep_plugged)
        return 0;
    return 3;
}

/* PLAT_VAUD_SwitchHP. On this set DAT_0176da40=0 and DAT_0176da00=1, so the
 * vendor takes the switch branch, not the table/simple branch. Mode 3
 * (sound output 1, EP off) is:
 *   Ctrl 0x2b {1} (FUN_008d0dc4(0)), Ctrl 0x15 {0} (FUN_008d0e10(0)),
 *   PLAT_AOUT_SpeakerConnect(0,0), then the two 9-spin gain groups.
 * The simple table branch is kept only for the equal-map profile. */
static void switch_hp(struct ctx *c, int mode)
{
    if (c->spk_map0 != c->spk_map1) {
        if (mode == 3 || mode == 4) {
            const int *g = g_hp_gain[mode];
            (void)ctrl_words(c, 0x2b, 1, 0, 0, 0);
            (void)ctrl_words(c, 0x15, 0, 0, 0, 0);
            c->spk_out[0] = 0; /* PLAT_AOUT_SpeakerConnect(0,0), state only */
            for (int i = 0; i < 9; i++)
                (void)ctrl_words(c, 0x2c, i, 4, g[0], g[1]);
            for (int i = 0; i < 9; i++)
                (void)ctrl_words(c, 0x2d, i, 4, g[2], g[3]);
            return;
        }
        /* Modes 1/2 and the default are not the stock sound-output path. */
    }
    if (mode < 0 || mode > 4) {
        (void)ctrl_words(c, 0x2b, 1, 0, 0, 0);
        (void)ctrl_words(c, 0x2b, 0, 0, 0, 0);
        return;
    }
    const int *g = g_hp_gain[mode];
    /* SetSpeakerDACCICGain(4, 0, g[0], g[1]) and (4, 1, g[2], g[3]) */
    for (int i = 0; i < 9; i++)
        (void)ctrl_words(c, 0x2c, i, 4, g[0], g[1]);
    for (int i = 0; i < 9; i++)
        (void)ctrl_words(c, 0x2d, i, 4, g[2], g[3]);
    (void)ctrl_words(c, 0x2b, 1, 0, 0, 0);
    (void)ctrl_words(c, 0x2b, 0, 0, 0, 0);
}

/* Cold-boot output connect + decoder start, direct ALSA writes.
 * Stock reaches the same state through PLAT_AOUT_SpeakerConnect's
 * _AOUT_AttachSPK EasySelects (0x72 main / 0x74 SPDIF / ...) and
 * plat_adec_start's EasySelect(0x33, dec0); neither attach table was
 * recovered, while these control writes were verified on-TV
 * (2026-12-16): with only the HAL chain every output stayed
 * "Main disconnect" and dec0 stayed "dec0 open" (silent); after the
 * writes the TV speakers and the SPDIF soundbar both sound. Values
 * are the ALSA enum indices: 0 = "Main connect", dec0 1 = start,
 * callback enable 1 = on. A failed write (e.g. EPERM on the hp
 * enable) is logged and does not stop the rest. */
static void outputs_connect(struct ctx *c)
{
    /* No "audio dec0 control" write here: plat_adec_connect's
     * EasySelect(0x32, 2, dec0tab) starts dec0 (verified on-TV:
     * readback "dec0 start" with the full tab; the direct ALSA
     * write returns -1 once started). */
    static const struct { const char *name; int value; } sets[] = {
        { "speaker out enable", 0 },
        { "spdif out enable", 0 },
        { "hp/line out nvt enable", 0 },
        { "main callback device out enable", 1 },
    };
    if (!c->h->alsa_set)
        return;
    for (size_t i = 0; i < sizeof sets / sizeof sets[0]; i++) {
        int rc = c->h->alsa_set(sets[i].name, sets[i].value);
        if (rc != 0)
            c->api->log(c->api->priv, OA_LOG_WARN,
                        "audio source: alsa %s=%d rc=%d",
                        sets[i].name, sets[i].value, rc);
    }
}

/* PLAT_AOUT_SetSpeakerVolume apply (FUN_00887154): EasySet by devId
 * (speaker index): 0->0x42 main, 1->0x45 HP, 2->0x4f SCART, 3->0x4a
 * SPDIF, with the stored L volume. The vendor applies for every
 * found speaker (dispatch on record type only); our earlier
 * spk_out==0 guard wrongly blocked speaker 0, whose connected
 * output unit is 0 (see speaker_hw_mute: unconnected is >= 3). */
static int speaker_volume_apply(struct ctx *c, int spk)
{
    static const int gain_code[4] = { 0x42, 0x45, 0x4f, 0x4a };
    int value, rc;
    if (spk < 0 || spk > 3 || c->spk_out[spk] >= 3)
        return -1;
    if (!c->h->easy_set)
        return -1;
    value = c->aout_vol[spk];
    rc = c->h->easy_set(gain_code[spk], &value, 0);
    if (rc != 0)
        c->api->log(c->api->priv, OA_LOG_WARN,
                    "audio source: EasySet spk=%d code=%#x vol=%d rc=%d",
                    spk, gain_code[spk], value, rc);
    return rc;
}

static void speaker_balance_apply(struct ctx *c, int channel);

/* ICE_SoundControlSetSoundOutputMode routing for the TV (0) and SPDIF
 * (1) / ARC (2) arms, cold-boot only (output_connect): mute the TV
 * speaker, balance, SPDIF PCM datatype, speaker-3 gain + unmute and
 * the SPDIF GPIO pin function, mirroring LAB_0078e702. The ARC port
 * enable (PLAT_VIN_Set_HDMI_ARC) is not modelled. Speaker 3 is the
 * SPDIF speaker record (type 3, EasySet gain 0x4a / mute 0x4b). */
static void sound_output_apply(struct ctx *c)
{
    if (!c->output_connect)
        return;
    if (c->sound_output == 1 || c->sound_output == 2) {
        /* _ice_AudioSetDigitalOut: for HDMI-class sources the
         * SPDIF datatype is 5 (EasySelect 0x1b id 2, DolbyDigital
         * ES) when the AudInfo stream-type bit is set in the
         * stock mask DAT_007e1f90, else the global PCM datatype
         * (id 1). PCM on this set reports type 26 (bit clear,
         * verified on-TV), bitstream types are the masked set.
         * Re-evaluated here on input select / output-mode change;
         * mid-stream format flips have no status-callback hook
         * in our stack (stock: _Ice_AUDStatusCB). */
        static const uint32_t spdif_dd_mask = 0x007a3882u;
        int fmt = c->h->audinfo_format ? c->h->audinfo_format() : -1;
        int datatype = (fmt >= 0 && fmt < 32 &&
                        (spdif_dd_mask >> fmt) & 1u) ? 5 : 0;
        c->api->log(c->api->priv, OA_LOG_INFO,
                    "audio source: audinfo_format=%d datatype=%d "
                    "sound_output=%d",
                    fmt, datatype, c->sound_output);
        (void)speaker_mute(c, c->spk_map0, 1);
        speaker_balance_apply(c, 0);
        (void)speaker_data_type(c, 3, datatype);
        c->aout_vol[3] = c->spdif_vol;
        if (speaker_volume_apply(c, 3) != 0)
            c->api->log(c->api->priv, OA_LOG_WARN,
                        "audio source: SPDIF speaker gain apply failed");
        (void)speaker_mute(c, 3, 0);
        if (c->h->spdif_gpio && c->h->spdif_gpio(1) != 0)
            c->api->log(c->api->priv, OA_LOG_WARN,
                        "audio source: SPDIF GPIO enable failed");
    } else if (c->sound_output == 0) {
        (void)speaker_mute(c, 3, 1);
        (void)speaker_mute(c, c->spk_map0, 0);
        if (c->h->spdif_gpio && c->h->spdif_gpio(0) != 0)
            c->api->log(c->api->priv, OA_LOG_WARN,
                        "audio source: SPDIF GPIO disable failed");
    }
}

/* _ice_Sound_ControlSetBalance(channel) -> PLAT_VAUD_SetSpeakerVolumeBalance
 * for the stock profile (digital-out/DAP branches zero the volume in
 * the vendor; with sound-output 1 and DAP off the table values pass
 * through): SetSpeakerBalance(bal+50) via Ctrl 0x16 {chan,bal}, then
 * volume-if-changed. Bal==0 skips the DRC/DB/post-gain side calls. */
static void speaker_balance_apply(struct ctx *c, int channel)
{
    if (channel < 0 || channel > 1)
        return;
    int spk = channel == 0 ? c->spk_map0 : c->spk_map1;
    if (spk < 0 || spk >= SPK_COUNT || !c->spk_found[spk])
        return;
    int vol = c->ice_vol[channel];
    int bal = c->ice_bal[channel];
    if (vol > 100)
        vol = 100;
    if (bal < -50)
        bal = -50;
    if (bal > 50)
        bal = 50;
    if (c->spk_out[spk] < 3) {
        int chan = spk == 1 ? 4 : spk == 2 ? 1 : 0;
        (void)ctrl_words(c, 0x16, chan, bal + 50, 0, 0);
    }
    if (c->aout_vol[spk] != vol) {
        c->aout_vol[spk] = vol;
        (void)speaker_volume_apply(c, spk);
    }
}

/* _ICE_Sound_ControlSetPostParamsValue(15) plugout tweaks on the captured
 * block (offsets from instructions @0x78cbca..0x78cc2e; the +0x48 word is
 * (sound-output != 4 && profile word6 == 1); profile word6 is 1 in the
 * static AQ default struct @0x175a9a8). Sent through the same AQuality
 * struct as vaud_init. */
static void postparams15_step(struct ctx *c)
{
    if (!c->pp_loaded || !c->h->audio_send)
        return;
    uint32_t *w = (uint32_t *)c->pp_work;
    memcpy(c->pp_work, c->pp, sizeof c->pp);
    w[0x60 / 4] = 0;
    w[0x5c / 4] = 1;
    w[0x49c / 4] = 0;
    w[0x498 / 4] = 1;
    w[0x390 / 4] = 0;
    w[0x38c / 4] = 1;
    w[0x374 / 4] = 0;
    w[0x370 / 4] = 1;
    w[0x4d8 / 4] = 0;
    w[0x4d4 / 4] = 1;
    w[0x48 / 4] = c->sound_output == 4 ? 0 : 1; /* profile word6 == 1 */
    w[0x44 / 4] = 1;
    w[0xa10 / 4] = 0;
    w[0xa0c / 4] = 1;
    w[0x1048 / 4] = 0;
    w[0x1044 / 4] = 1;
    w[0x169c / 4] = 0;
    w[0x1698 / 4] = 1;
    uint32_t post[0x38 / 4];
    memset(post, 0, sizeof post);
    post[0] = (uint32_t)(uintptr_t)c->pp_work;
    post[1] = 0x18a0;
    post[10] = (uint32_t)(uintptr_t)c->pp_work;
    (void)c->h->audio_send("AQuality", post, 0x38);
}

/* _ICE_Sound_ControlSetPostParamsValue(16) plugin tweaks on the captured
 * block (instructions @0x78cc60..0x78cd90; profile struct @0x175a9a8
 * static words word0=1, word1=0, word2=0, word4=0, word6=1, word18=5,
 * word25=0, bytes+0x2c..0x30=0). Gates on this set: NTSMode off (no
 * devprofile file -> int-read default 0) so +0x00 = (word0==1);
 * DTSVirtualX off (swprofile type-5 value 0) so no DTSVX fill /
 * ForceDisable; DAP gate word18=5 outside 1..4 so the else stores.
 * SetSurroundSoundPara byte stores @+0x378..0x37e are unconditional.
 * +0x4d8 derives from captured-block words +0x4dc/+0x734. */
static void postparams16_step(struct ctx *c)
{
    if (!c->pp_loaded || !c->h->audio_send)
        return;
    uint32_t *w = (uint32_t *)c->pp_work;
    memcpy(c->pp_work, c->pp, sizeof c->pp);
    w[0x00 / 4] = 1; /* !NTSMode: (profile word0 == 1) */
    w[0x60 / 4] = 1; /* profile word0 != 0 */
    for (int i = 0; i < 5; i++)
        c->pp_work[0x64 + i] = 0; /* profile bytes +0x2c.. */
    w[0x5c / 4] = 1;
    w[0x49c / 4] = 0; /* !(word0!=0 && word1==1) */
    w[0x498 / 4] = 1;
    w[0x390 / 4] = 0; /* word4!=1 */
    w[0x38c / 4] = 1;
    w[0x374 / 4] = 0; /* word2==1 is false */
    /* _ice_Sound_Control_SetSurroundSoundPara byte stores. */
    c->pp_work[0x378] = 3;
    c->pp_work[0x37a] = 7;
    c->pp_work[0x37b] = 15;
    c->pp_work[0x379] = 4;
    c->pp_work[0x37c] = 5;
    c->pp_work[0x37d] = 0;
    c->pp_work[0x37e] = 4;
    w[0x370 / 4] = 1;
    w[0x3d0 / 4] = 1;
    w[0x3d4 / 4] = w[0x374 / 4];
    /* DTSVirtualX disabled on this set: no fill / ForceDisable. */
    w[0x4d8 / 4] = w[0x4dc / 4] != 0 ? 1 : (w[0x734 / 4] != 0);
    w[0x4d4 / 4] = 1;
    w[0x44 / 4] = 1;
    w[0x48 / 4] = 1; /* profile word6 == 1 */
    /* DAP gate (word18=5) not in 1..4: else-branch stores. */
    w[0xa10 / 4] = 0;
    w[0x1048 / 4] = 0;
    w[0xa0c / 4] = 1;
    w[0x1044 / 4] = 1;
    uint32_t post[0x38 / 4];
    memset(post, 0, sizeof post);
    post[0] = (uint32_t)(uintptr_t)c->pp_work;
    post[1] = 0x18a0;
    post[10] = (uint32_t)(uintptr_t)c->pp_work;
    (void)c->h->audio_send("AQuality", post, 0x38);
}

/* DEV_AMP_Mute / DEV_AMP_HP_Mute via the audio.amp service (main amp;
 * vendor count is 1 on this set per the live descriptor). Looked up
 * per event; hp_mute needs provider v3 (extended controls). flagA
 * (gb8LineOutFronHeadPhoneFinished) is modeled 1 after boot apply (the
 * setter's already-desired shortcut or full path both end finished=1);
 * pair4 gates one HP step in the handler caller. */
static void amp_set_mute(struct ctx *c, int on)
{
    if (!c->api->lookup)
        return;
    const oa_audio_amp_iface *a =
        c->api->lookup(c->api->priv, OA_SVC_AUDIO_AMP, 1);
    if (a && a->set_mute)
        (void)a->set_mute(on);
    if (a)
        c->api->release(c->api->priv, OA_SVC_AUDIO_AMP);
}

/* Submit the AD82587 hardware init once (vendor DEV_AMP_Init runs at
 * platform init; nobody else in our stack ever called the amp
 * service init, so at cold boot the amp stayed unprogrammed/muted).
 * The owner has a single job slot: a mute submitted while Init is
 * pending is rejected -EBUSY (and dropped), so poll for completion
 * here, then unmute. Init ends with the vendor Mute(1) step; the
 * stock flow unmutes after DEV_AMP_Init when the path is ready. */
static void amp_submit_init(struct ctx *c)
{
    const oa_audio_amp_iface *a;
    int rc;
    if (!c->api->lookup)
        return;
    a = c->api->lookup(c->api->priv, OA_SVC_AUDIO_AMP, 1);
    if (!a || !a->init) {
        c->api->log(c->api->priv, OA_LOG_WARN,
                    "audio source: amp service unavailable for init");
        return;
    }
    rc = a->init();
    c->api->log(c->api->priv, rc ? OA_LOG_WARN : OA_LOG_INFO,
                "audio source: amp init submitted rc=%d", rc);
    if (rc == 0 || rc == -EBUSY) {
        int i;
        c->amp_init_done = 1;
        if (a->state) {
            for (i = 0; i < 60; i++) {
                oa_audio_amp_status st;
                if (a->state(&st) != 0 || !st.busy)
                    break;
                if (c->h->delay_ms)
                    c->h->delay_ms(50);
            }
        }
    }
    c->api->release(c->api->priv, OA_SVC_AUDIO_AMP);
    if (c->amp_init_done)
        amp_set_mute(c, 0);
}

static void amp_hp_mute(struct ctx *c, int on)
{
    if (!c->api->lookup)
        return;
    const oa_audio_amp_iface *a =
        c->api->lookup(c->api->priv, OA_SVC_AUDIO_AMP, 3);
    if (a && a->hp_mute)
        (void)a->hp_mute(on);
    if (a)
        c->api->release(c->api->priv, OA_SVC_AUDIO_AMP);
}

/* _ice_SoundControlSetHeadphoneVolume(handle, vol): clamp (negative
 * -> 0 via the sign mask, >99 -> 100), SeFTOHPVolume (VAUD state
 * only), ICE-table headphone volume store, then SetBalance(1) unless
 * EP is out with sound-output 3/4. */
static void set_headphone_volume_ice(struct ctx *c, int vol)
{
    if (vol < 0)
        vol = 0;
    if (vol > 99)
        vol = 100;
    c->ice_vol[1] = vol;
    if (!c->ep_plugged && (c->sound_output == 3 || c->sound_output == 4))
        return;
    speaker_balance_apply(c, 1);
}

/* ICE_SoundControlSetLineoutFromHeadphone(handle, on): the toggle
 * behind NovoSoundSettings::enableDigitalAudioLineoutHeadphone
 * (persisted best-effort through the settings service first, as in
 * the vendor). FROST_Sleep(50) delays are skipped (timing only, as
 * in the event-17 handler); SeFTOLineOutFronHeadPhone is VAUD state
 * only. Returns 0 (applied or already-desired shortcut), -2 when
 * disabled. */
static int set_lineout(struct ctx *c, int on)
{
    if (!c->enabled)
        return -2;
    on = on != 0;
    if (c->api->lookup) {
        const oa_settings_iface *s =
            c->api->lookup(c->api->priv, OA_SVC_SETTINGS, 1);
        if (s && s->set_int)
            (void)s->set_int("m_audio_lineout_headphone", on);
        if (s)
            c->api->release(c->api->priv, OA_SVC_SETTINGS);
    }
    if (on == c->lineout_on && !c->lineout_force) {
        c->lineout_finished = 1;
        return 0;
    }
    int was_finished = c->lineout_finished;
    c->lineout_force = 0;
    if (was_finished && c->ep_plugged) {
        (void)speaker_mute(c, c->spk_map1, 1); /* _ice_Get_PlatSPKType(1) */
        amp_hp_mute(c, 1);
    }
    c->lineout_on = on;
    int hpvol = c->hp_vol_char;
    if (on && hpvol != 0)
        hpvol = 'd';
    set_headphone_volume_ice(c, hpvol);
    int so = c->sound_output;
    if (so == 3) {
        if (c->ep_plugged) {
            postparams15_step(c);
            switch_hp(c, 1);
        }
        /* EP out: neither PostParams(15) nor SwitchHP (@0x78e5a6). */
    } else if (so == 4) {
        switch_hp(c, 2);
    } else if (so == 0 || !on) {
        switch_hp(c, 3);
    } else {
        switch_hp(c, 4);
    }
    if (was_finished) {
        amp_hp_mute(c, 0);
        (void)speaker_mute(c, c->spk_map1, 0);
    }
    c->lineout_finished = 1;
    return 0;
}

/* ICE_SoundControlSetSoundOutputMode: persist m_sound_output_mode
 * (Geluid enum 0=TV,1=SPDIF,2=HDMI ARC,3=HEADPHONE,4=LINEOUT — the
 * same values applyUserPreferencesSettings passes to the ICE setter
 * at boot), then re-run the SwitchHP mode select for the new output
 * and, at cold boot, the ALSA output connect. Returns 0, -1 on a bad
 * value, -2 when disabled. */
static int set_sound_output(struct ctx *c, int so)
{
    if (!c->enabled)
        return -2;
    if (so < 0 || so > 4)
        return -1;
    c->sound_output = so;
    if (c->api->lookup) {
        const oa_settings_iface *s =
            c->api->lookup(c->api->priv, OA_SVC_SETTINGS, 1);
        if (s && s->set_int)
            (void)s->set_int("m_sound_output_mode", so);
        if (s)
            c->api->release(c->api->priv, OA_SVC_SETTINGS);
    }
    switch_hp(c, hp_mode(c));
    if (c->output_connect)
        outputs_connect(c);
    sound_output_apply(c);
    c->api->log(c->api->priv, OA_LOG_INFO,
                "audio source: sound output -> %d", so);
    return 0;
}

/* PLAT_OS event-17 handler (0x7ddd44, registered by ICE_AudioInit).
 * Plugout: sound-output 4 -> mode 2, 3 -> mode 1, else mode 3.
 * Plugin:  sound-output 4 -> mode 2, else mode 3. SwitchHP selection,
 * grounded speaker steps (mute/HWMute/datatype), the balance step
 * (SetBalance -> Ctrl 0x16 + volume-if-changed), post-params(15/16) and
 * the amp-mute steps (incl. flagA/pair4-gated) are reproduced
 * (EARPHONE-EVENT17-2026-12-11). */
static int earphone_event_mode(const struct ctx *c, int plugin)
{
    if (plugin)
        return c->sound_output == 4 ? 2 : 3;
    if (c->sound_output == 4)
        return 2;
    if (c->sound_output == 3)
        return 1;
    return 3;
}

static void on_earphone(const void *ev, void *ud)
{
    struct ctx *c = ud;
    const oa_earphone_event *e = ev;
    if (!c || !e)
        return;
    c->ep_plugged = e->plugin != 0;
    if (!c->enabled)
        return;
    int so = c->sound_output;
    int mode = earphone_event_mode(c, c->ep_plugged);
    if (!c->ep_plugged) {
        /* Plugout pair-unequal path (pair = spk_map0/1, unequal on this
         * set): speaker steps precede the SwitchHP mode select. The
         * pair0 SetSpeakerMute argument in the else branch is a runtime
         * flag byte (0x18e9e10) not yet recovered — deferred. */
        if ((so == 3 || so == 4) && c->spk_map0 != c->spk_map1) {
            (void)speaker_mute(c, c->spk_map0, 1);
            (void)speaker_hw_mute(c, c->spk_map0, 1);
            (void)speaker_data_type(c, c->spk_map0, 4);
        }
        switch_hp(c, mode);
        if (so == 3 || so == 4) {
            speaker_balance_apply(c, 1);
            postparams15_step(c);
            if (c->lineout_finished && !c->pair4)
                amp_hp_mute(c, 0);
            amp_set_mute(c, 1);
        }
        if (so != 3 && so != 4) {
            (void)speaker_mute(c, c->spk_map1, 0);
            /* SetSpeakerMute(pair0, ICE table entry0 word0 low byte =
             * main volume low byte; 0 at DB defaults). */
            (void)speaker_mute(c, c->spk_map0, c->ice_vol[0] & 0xff);
            amp_set_mute(c, 0);
            if (!c->pair4)
                amp_hp_mute(c, 0);
        }
    } else {
        switch_hp(c, mode);
        /* Plugin else-branch: datatype skip (arg = runtime amp-type
         * word), SetBalance(0), SetSpeakerMute(pair0, vol byte), HWMute(0). */
        if (so != 4) {
            speaker_balance_apply(c, 0);
            (void)speaker_mute(c, c->spk_map0, c->ice_vol[0] & 0xff);
            (void)speaker_hw_mute(c, c->spk_map0, 0);
            postparams16_step(c);
            if (so == 0 || so == 3) {
                if (c->lineout_finished)
                    amp_set_mute(c, 0);
                amp_hp_mute(c, 1);
            }
        } else {
            amp_set_mute(c, 1);
        }
    }
    c->api->log(c->api->priv, OA_LOG_INFO,
                "audio source: earphone %s -> SwitchHP %d",
                c->ep_plugged ? "plugin" : "plugout", mode);
}

static int select_source(struct ctx *c, int src)
{
    if (!c->enabled)
        return -2;
    if (src < 0 || src > 55)
        return -1;
    int mapped = g_ain_source[src];
    if (c->amp_init_cfg && !c->amp_init_done)
        amp_submit_init(c);
    if (!c->ain_ready)
        ain_init(c);
    if (!c->vaud_ready)
        vaud_init(c);
    (void)ain_path_config(c, mapped);
    (void)soft_mute(c, 1, 1);
    for (int spk = 0; spk < 4; spk++)
        c->spk_out[spk] = 0; /* PLAT_AOUT_SpeakerConnect(spk, 0), state only */

    if (src != 10) {
        (void)ain_connect(c, c->ain_id[0], mapped, 0);
        /* PLAT_AIN_Enable is a range check + trace only on this firmware. */
        if (c->ain_id[0] < 0 || c->ain_id[0] > 1)
            return -1;
    }
    /* Cold boot: the state-only connect above leaves every ALSA
     * output disconnected; apply the verified direct writes after
     * ain_connect so dec0 is already opened by the EasySelect chain
     * (opt-in, cold profile only). */
    if (c->output_connect)
        outputs_connect(c);
    if (is_adc_source(src) && c->h->delay_ms)
        c->h->delay_ms(c->adc_delay_ms);

    /* PLAT_AOUT_Connect(0, mapped, ain_id): state only on this firmware. */
    c->aout_in[0] = c->ain_id[0];
    (void)aout_mute(c, 0, 0);
    /* ICE_AudioStart @0x7e2992: if pair4 set and EP plugged, HP-unmute
     * amp0; pair4 is then cleared unconditionally. */
    if (c->pair4) {
        if (c->ep_plugged)
            amp_hp_mute(c, 0);
        c->pair4 = 0;
    }
    switch_hp(c, hp_mode(c));
    /* Cold boot: the amp init job was just queued above; apply the
     * main-channel balance/volume (EasySet gain code for the mapped
     * speaker) and unmute behind it in the owner queue. Without
     * this the gain register stays at the baseline (silent) even
     * though the init writes succeeded. Runtime takeover keeps
     * stock's applied gain (amp_init_cfg off there). */
    if (c->amp_init_cfg) {
        speaker_balance_apply(c, 0);
        amp_set_mute(c, 0);
    }
    /* The HDMI branch of ICE_AudioStart has no explicit soft-mute release;
     * _ice_AudioSwitchPath2MM ends with SetSoftMute(0,1). This opt-in mirrors
     * that recovered unmute for the acceptance test. */
    if (c->unmute) {
        c->api->log(c->api->priv, OA_LOG_INFO,
                    "audio source: speaker release (0,1)");
        (void)soft_mute(c, 0, 1);
    }
    /* Cold boot: apply the persisted sound-output routing (SPDIF:
     * TV muted, speaker 3 live; TV: speaker 3 muted) after the
     * soft-mute release above, mirroring the boot-time
     * SetSoundOutputMode. */
    sound_output_apply(c);
    c->current = src;
    c->api->log(c->api->priv, OA_LOG_INFO,
                "audio source -> %d (ain 0x%x, out0 in %d)", src, mapped,
                c->aout_in[0]);
    return 0;
}

/* ExternalAVSourceManager interface table (0x0175de8c, 13 records of 0x38)
 * video device -> audio device. The Bronlijst source types 15..20 are the
 * video-device values; HDMI4 (22) is included for completeness. TV (0) uses
 * the DVB/ATV route and has no external interface. */
static int video_audio_device(int video_type)
{
    switch (video_type) {
    case 15: return 0x23; /* CVBS, EXT index 2 */
    case 16: return 0x29; /* VGA/PC, index 9 */
    case 17: return 0x25; /* HDMI1, index 4 */
    case 18: return 0x26; /* HDMI2, index 5 */
    case 19: return 0x27; /* HDMI3, index 6 */
    case 20: return 0x29; /* YPbPr, index 8 */
    case 22: return 0x28; /* HDMI4, index 7 */
    case 29: return 11;   /* Wireless Display: MM path, g_ain_source 0x1200 */
    case 30: return 11;   /* APM/AV Share: same MM path (SwitchPath2MM) */
    default: return -1;
    }
}

static int pub_select_video(int video_type)
{
    if (!g_ctx)
        return -1;
    int dev = video_audio_device(video_type);
    if (dev < 0)
        return -1;
    return select_source(g_ctx, dev);
}

static int iface_current(void)
{
    return g_ctx ? g_ctx->current : -1;
}
static int iface_available(void)
{
    return g_ctx && g_ctx->h ? 1 : 0;
}
static int pub_select(int src)
{
    return g_ctx ? select_source(g_ctx, src) : -1;
}
static int pub_set_lineout(int on)
{
    return g_ctx ? set_lineout(g_ctx, on) : -1;
}
static int pub_get_lineout(int *out)
{
    if (!g_ctx || !out)
        return -1;
    *out = g_ctx->lineout_on ? 1 : 0;
    return 0;
}
static int pub_set_sound_output(int mode)
{
    return g_ctx ? set_sound_output(g_ctx, mode) : -1;
}
static int pub_get_sound_output(int *out)
{
    if (!g_ctx || !out)
        return -1;
    *out = g_ctx->sound_output;
    return 0;
}
static const oa_audio_source_iface g_iface = {
    .select_source = pub_select,
    .select_video_type = pub_select_video,
    .current_source = iface_current,
    .is_available = iface_available,
    .set_lineout_headphone = pub_set_lineout,
    .get_lineout_headphone = pub_get_lineout,
    .set_sound_output = pub_set_sound_output,
    .get_sound_output = pub_get_sound_output
};

static int m_init(const oa_host_api *api, void **out)
{
    if (!api || api->size < sizeof(oa_host_api) || api->abi != OA_ABI_VERSION)
        return -1;
    struct ctx *c = calloc(1, sizeof *c);
    if (!c)
        return -1;
    c->api = api;
    c->h = oa_audio_source_hal();
    c->current = -1;
    c->soft_last = 0;
    c->mute_mask = 0;
    c->ain_ready = 0;
    c->path_src = -1;
    c->path_port = -1;
    c->vaud_ready = 0;
    c->ain_id[0] = c->ain_id[1] = 0;
    c->ain_src[0] = c->ain_src[1] = -1;
    c->aout_in[0] = c->aout_in[1] = c->aout_in[2] = -1;
    for (int i = 0; i < SPK_COUNT; i++) {
        c->spk_out[i] = 0x7fff;
        c->spk_found[i] = 0;
        c->spk_type[i] = i;
        c->spk_mute[i] = 1;
    }
    *out = c;
    g_ctx = c;
    return 0;
}

static int cfg_int(struct ctx *c, const char *key, int def)
{
    const char *v = c->api->config_get(c->api->priv, key, NULL);
    if (!v || !*v)
        return def;
    return atoi(v);
}

static int m_start(void *v)
{
    struct ctx *c = v;
    if (!c->h)
        return -1;
    c->enabled = c->api->config_get(c->api->priv, "audio.source_enable", "0")[0] == '1';
    c->adc_delay_ms = (unsigned)cfg_int(c, "audio.source.adc_delay_ms", 200);
    if (c->adc_delay_ms > 2000)
        c->adc_delay_ms = 2000;
    c->mute_mask = cfg_int(c, "audio.source.mute_mask", 0);
    c->sound_output = cfg_int(c, "audio.source.sound_output", 1);
    if (c->sound_output < 0 || c->sound_output > 4)
        c->sound_output = 1;
    /* The settings DB wins over the conf default, as in stock
     * (applyUserPreferencesSettings applies m_sound_output_mode at
     * boot). The DB may not be started yet at our start; the conf
     * value stays then and the UI setter persists changes. */
    if (c->api->lookup) {
        const oa_settings_iface *s =
            c->api->lookup(c->api->priv, OA_SVC_SETTINGS, 1);
        if (s) {
            int so;
            if (s->get_int && s->get_int("m_sound_output_mode", &so) == 0 &&
                so >= 0 && so <= 4)
                c->sound_output = so;
            c->api->release(c->api->priv, OA_SVC_SETTINGS);
        }
    }
    c->output_connect = cfg_int(c, "audio.source.output_connect", 0) != 0;
    c->spdif_vol = cfg_int(c, "audio.source.spdif_volume", 100);
    if (c->spdif_vol < 0)
        c->spdif_vol = 0;
    if (c->spdif_vol > 100)
        c->spdif_vol = 100;
    c->aout_vol[3] = c->spdif_vol;
    c->amp_init_cfg = cfg_int(c, "audio.source.amp_init", 0) != 0;
    c->ep_plugged = cfg_int(c, "audio.source.ep_plugged", 0) != 0;
    /* ICE table defaults from the stock settingsDB copies: main volume
     * m_volume=0 (DB row wins over the applyDefaults 15 seed — see
     * EARPHONE-EVENT17), headphone volume 20, balances 0 (center). */
    c->ice_vol[0] = cfg_int(c, "audio.source.volume", 0);
    c->ice_vol[1] = cfg_int(c, "audio.source.headphone_volume", 20);
    c->ice_bal[0] = cfg_int(c, "audio.source.balance", 0);
    c->ice_bal[1] = cfg_int(c, "audio.source.headphone_balance", 0);
    c->pair4 = 1;
    /* Boot apply (applyUserPreferencesSettings @0xf1fdf8) calls the
     * lineout setter with the DB bool; the runtime toggle path
     * (nebula JS binding -> NEBULA C API -> NebulaSoundSettings ->
     * NovoSoundSettings virtual -> EASI -> SoundController -> ICE
     * setter) ends in the same setter. Shortcut and full path both
     * end with finished=1, so the flagA invariant holds either way. */
    c->lineout_finished = 1;
    /* Boot state only: the boot-apply full path (when the pref is on)
     * is not replayed here; select_source's SwitchHP covers the mode
     * select. hp_vol_char starts at the headphone volume default. */
    c->lineout_on = cfg_int(c, "audio.source.lineout_headphone", 0) != 0;
    c->lineout_force = 0;
    c->hp_vol_char = c->ice_vol[1];
    c->spk_map0 = cfg_int(c, "audio.source.spk_map0", 0);
    c->spk_map1 = cfg_int(c, "audio.source.spk_map1", 1);
    c->unmute = cfg_int(c, "audio.source.unmute", 0) != 0;
    /* Stock speaker table: 0..3 exist with types 0..3; 4..8 do not. */
    for (int i = 0; i < 4; i++) {
        char key[32];
        snprintf(key, sizeof key, "audio.source.spk%d_type", i);
        c->spk_type[i] = cfg_int(c, key, i);
        if (c->spk_type[i] < 0 || c->spk_type[i] > 3)
            c->spk_type[i] = i;
        c->spk_found[i] = 1;
        c->spk_out[i] = 0; /* PLAT_Audio_Init connects speakers 0..3 to out 0 */
    }
    /* PLAT_Audio_Init static registrations (SetPathConfig(spk,port)):
     * record type @+0x28 = port, found = 1. */
    {
        static const int ports[SPK_COUNT] = { 1, 5, 6, 7, 0, 8, 0, 0, 0 };
        for (int i = 0; i < SPK_COUNT; i++)
            c->spk_port[i] = ports[i];
    }
    c->current = -1;
    c->soft_last = 0;
    c->ain_src[0] = c->ain_src[1] = -1;
    c->ain_ready = 0;
    c->path_src = -1;
    c->path_port = -1;
    c->vaud_ready = 0;
    c->pp_loaded = 0;
    if (c->api->publish(c->api->priv, OA_SVC_AUDIO_SOURCE, 3, &g_iface) != 0)
        c->api->log(c->api->priv, OA_LOG_WARN,
                    "audio_source service already published");
    if (c->api->subscribe)
        c->earphone_sub = c->api->subscribe(c->api->priv, OA_TOPIC_EARPHONE,
                                            on_earphone, c);
    c->api->log(c->api->priv, OA_LOG_INFO,
                "audio_source: ICE_AudioStart external branch %s "
                "(unmute %d, sound %d, ep %d)",
                c->enabled ? "enabled" : "disabled (audio.source_enable=1 to allow)",
                c->unmute, c->sound_output, c->ep_plugged);
    return 0;
}

static int m_quiesce(void *v)
{
    struct ctx *c = v;
    if (!c) return 0;
    c->enabled = 0;
    if (c->earphone_sub && c->api->unsubscribe) {
        c->api->unsubscribe(c->api->priv, c->earphone_sub);
        c->earphone_sub = 0;
    }
    c->api->release(c->api->priv, OA_SVC_AUDIO_SOURCE);
    c->api->unpublish(c->api->priv, OA_SVC_AUDIO_SOURCE);
    return 0;
}

static void m_stop(void *v)
{
    struct ctx *c = v;
    c->enabled = 0;
    if (c->earphone_sub && c->api->unsubscribe) {
        c->api->unsubscribe(c->api->priv, c->earphone_sub);
        c->earphone_sub = 0;
    }
    c->api->release(c->api->priv, OA_SVC_AUDIO_SOURCE);
    c->api->unpublish(c->api->priv, OA_SVC_AUDIO_SOURCE);
    c->current = -1;
}

static void m_destroy(void *v)
{
    if (g_ctx == v)
        g_ctx = NULL;
    free(v);
}

/* Routing state is in-memory and re-applied on every select; the
 * HAL session survives RAM suspend in-kernel. The amp owner does
 * not (audio_amp tears down and recreates its generation on
 * resume), so clear amp_init_done: the next select re-submits the
 * amp Init and re-applies balance/gain/unmute. */
static int m_suspend(void *v) { (void)v; return 0; }
static int m_resume(void *v)
{
    struct ctx *c = v;
    if (c)
        c->amp_init_done = 0;
    return 0;
}

static const oa_module g_module = {
    .magic = OA_MODULE_MAGIC,
    .abi = OA_ABI_VERSION,
    .size = sizeof(oa_module),
    .name = "audio_source",
    .version = "0.1",
    .requires = { "", 0 },
    .init = m_init,
    .start = m_start,
    .stop = m_stop,
    .destroy = m_destroy,
    .quiesce = m_quiesce,
    .suspend = m_suspend,
    .resume = m_resume,
};

OA_MODULE_EXPORT(g_module)
