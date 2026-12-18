/* Audio-source HAL seam for the recovered ICE_AudioStart external branch.
 *
 * The vendor code for this route is inside aurora.elf (PLAT_AIN_Connect,
 * PLAT_AOUT_*, PLAT_VAUD_SetSoftMute, plat_adec_connect, plat_audio_connect);
 * only the libNDAL3 calls are exported. The module mirrors the PLAT functions
 * and uses this seam for the raw HAL calls, so the exact order and arguments
 * are host-testable without a TV.
 *
 * Firmware evidence: AUDIO-SOURCE-TRANSPORT-2026-11-09 and
 * SOURCE-PATH-2026-11-09. All pointers are caller-owned.
 */
#ifndef OPENAURORA_AUDIO_SOURCE_HAL_H
#define OPENAURORA_AUDIO_SOURCE_HAL_H

#include <stdint.h>

struct oa_audio_source_hal {
    /* Hal_Audio_Ctrl(op, params): params is a 0x38-byte payload whose word0
     * is the sub-command and word1 the value. Used with op 0x2a for PIP. */
    int (*audio_ctrl)(int op, void *params38);
    /* Hal_Audio_EasySelect(path, id, records): records is an array of
     * {int id; char name[0x28]} entries; the HAL matches id, compares the
     * record name with an ALSA control name and writes its index. */
    int (*easy_select)(int path, int id, const void *records);
    /* Hal_Audio_EasySet(item, value, zero). */
    int (*easy_set)(int item, const void *value, int zero);
    /* Hal_Audio_KItem(code) followed by Hal_Audio_SetControl(kitem,
     * {code, value, 0}). */
    int (*kitem_set)(int code, const void *value);
    /* Hal_Audio_Send(name, params, len): PLAT_AIN_SetPathConfig sends
     * "MuxInput" with a 0x38-byte {source, port} payload. */
    int (*audio_send)(const char *name, void *params, int len);
    /* Hal_Audio_DualCmd(op, params): PLAT_VAUD_Init sends 0x4a with a zeroed
     * 0x38-byte payload. */
    int (*audio_dual_cmd)(int op, void *params);
    void (*delay_ms)(unsigned ms);
    /* Direct ALSA control write by name on card 0, control index 0
     * (vendor libasound): value is the integer/boolean/enumerated
     * value. Used for the output-connect and dec0-start controls the
     * HAL EasySelect chain does not reach at cold boot (verified
     * on-TV 2026-12-16: speaker/spdif "Main connect", dec0 start). */
    int (*alsa_set)(const char *name, int value);
    /* DEV_GPIO_SetSPDIFOUT(on): resolve the SPDIF_OUT pin function
     * (ntgpio description ioctl) and write its altmode (fun pin) when
     * on, altmode 0 when off. */
    int (*spdif_gpio)(int on);
    /* Hal_Audio_Load_AudInfo(0) word+8: current input stream type
     * (PLAT_AIN_GetStatus copies exactly this word; stock
     * _ice_AudioSetDigitalOut selects the SPDIF datatype/transcode
     * from it). Returns -1 when unavailable. */
    int (*audinfo_format)(void);
};

const struct oa_audio_source_hal *oa_audio_source_hal(void);

#endif
