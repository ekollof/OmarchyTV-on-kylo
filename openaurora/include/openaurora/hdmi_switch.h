/* HDMI switch port map, recovered from the shipped modules.
 *
 * ntkndphdmiswitch.ko `_ndp_hdmi_switch_vidioc_s_input` @ 0x7ac:
 *   index 1..3 load CSWTCH.112 (.rodata+0x8c) = {13,14,15};
 *   every other index stores source id 12. The id is written to
 *   ndp_SRC_ConnectInfo+0x20 and the +0x70 flag is set.
 * ntkndphdmi.ko `tztv_hdmi_int_switch_connect_port` @ 0x1070:
 *   port 0..3 -> source ids 12,13,14,15 at the same +0x20.
 * PLAT_VIU_GET_HDMI_IDENT arguments 0..3 are HPD pins, not this
 * ioctl's index (SOURCE-LOSS-FALLBACK-2026-11-12). Index 0 is the
 * s_input fallback (source id 12). Indexes 1..3 are CSWTCH.112
 * (ids 13..15).
 *
 * Aurora table A sends index 3 for both HDMI1 and HDMI2, so both
 * used to leave +0x20 at 0x0f. On the glass (2026-12-16, Deck docked
 * in the HDMI1 socket, host in the HDMI2 socket): index 0 (source
 * id 12) captures the host desktop clean; index 1 (id 13) shows
 * free-run bars (no device in that socket); index 3 (id 15)
 * captures the Deck clean and the panel shows it full-screen.
 * HDMI1 uses index 3 (id 15), HDMI2 index 0 (id 12). The middle
 * indexes 1/2 (ids 13/14) for HDMI4/HDMI3 are untested (no device
 * plugged there tonight). VPLT 0x4c4 still sends table A.
 */
#ifndef OPENAURORA_HDMI_SWITCH_H
#define OPENAURORA_HDMI_SWITCH_H

#include <stdint.h>

/* Kernel source id stored at connect-info +0x20 for an S_INPUT index. */
static inline int oa_hdmi_switch_source_id(int index)
{
    static const int cswtch_112[3] = { 13, 14, 15 };
    if (index >= 1 && index <= 3)
        return cswtch_112[index - 1];
    return 12;
}

/* VIN source type -> S_INPUT index on /dev/video28. -1 = not a switch port. */
static inline int oa_hdmi_switch_index(int type)
{
    switch (type) {
    case 17: return 3; /* HDMI1, kernel id 15; Deck on the glass */
    case 18: return 0; /* HDMI2, kernel id 12; host desktop on the glass */
    case 19: return 2; /* HDMI3, kernel id 14 (untested order) */
    case 22: return 1; /* HDMI4, kernel id 13 (untested order) */
    default: return -1;
    }
}

static inline int oa_hdmi_kernel_id(int type)
{
    int index = oa_hdmi_switch_index(type);
    if (index < 0)
        return -1;
    return oa_hdmi_switch_source_id(index);
}

/* ice_PQ_RestoreToDefault @ 0x7766bc copies the nine words from
 * PLAT_VIN_GetHDMIExtraInfo(path, 4) and, when word 1 is 4, stores 2
 * before PLAT_PQ_SHELL_SetHdmiHDRInfo. */
static inline void oa_hdmi_hdr_fix(uint32_t words[9])
{
    if (words && words[1] == 4u)
        words[1] = 2u;
}

/* Idle UI clock (1 Hz) must not present while an external plane is showing
 * and no overlay needs a frame. The video plane is not that clock. */
static inline int oa_ui_clock_presents(int source_external, int overlay)
{
    if (source_external && !overlay)
        return 0;
    return 1;
}

#endif
