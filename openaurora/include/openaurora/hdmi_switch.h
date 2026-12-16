/* HDMI/source mapping, recovered from the shipped firmware.
 *
 * Stock userspace separates the ICE external video-device number
 * (ICE_ExternalGetVideoDevice: HDMI1=17, HDMI2=18, HDMI3=19,
 * HDMI4=22, YPbPr=20, VGA=16, CVBS=15, EXT1=14/21, ...) from the
 * PLAT_VIU internal source type. ICE_VideoSelectSource @ 0x7d5a34
 * maps video device -> internal source type via the 16-byte row
 * table at 0x12d7244 before calling PLAT_VIU_ChangeInput:
 *
 *   row vd: [vd, default, swapped, board_c]  (column offset indexed
 *   by the global at 0x1796a2c, written in ICE_HardwareInit:
 *   0 default, 1 Profile_IsHDMISwapped(), 2 Profile_BoardType()==12).
 *
 * Default column values (field1) used here:
 *   vd 17 (HDMI1) -> 17, vd 18 (HDMI2) -> 14, vd 19 (HDMI3) -> 15,
 *   vd 22 (HDMI4) -> 16, vd 20 (YPbPr) -> 10, vd 16 (VGA) -> 19,
 *   vd 15 (BACK AV/CVBS) -> 4, vd 14 (EXT1) -> 20, vd 21 -> 21,
 *   vd 8 (DTV tuner) -> 0.
 *
 * The internal source type then indexes aurora table A at
 * 0x013b9e78 (g_input_id in modules/source/source.c) for
 * VPLT 0x4c4 and Hal_Vin_SelectInput:
 *   type 14 -> 0, 15 -> 1, 16 -> 2, 17 -> 3 (g_input_aux 0).
 * On /dev/video28 (ndp-hdmi-switch, _ndp_hdmi_switch_vidioc_s_input
 * @ 0x7ac) VIDIOC_S_INPUT index 0..3 stores kernel source id
 * 12..15 in ndp_SRC_ConnectInfo+0x20 (CSWTCH.112 {13,14,15} for
 * 1..3, else 12). HDMI1 (internal 17) -> index 3 -> source id 15
 * (Deck socket); HDMI2 (internal 14) -> index 0 -> source id 12
 * (host socket). Verified on the glass 2026-12-16.
 */
#ifndef OPENAURORA_HDMI_SWITCH_H
#define OPENAURORA_HDMI_SWITCH_H

#include <stdint.h>

/* External ICE video device -> internal PLAT_VIU source type
 * (icevid_src_mapping @ 0x7d449c, default column at 0x12d7244).
 * Our source service keeps internal tuner/decoder types 0..13
 * unchanged (TV=0, DTV=1, decoder 2/3); 25 stays disconnect. */
static inline int oa_source_viu_type(int vd)
{
    static const unsigned char map[0x22] = {
        0, 25, 25, 25, 25, 25, 25, 25,
        0, 25, 1, 2, 25, 1, 20, 4,
        19, 17, 14, 15, 10, 21, 16, 25,
        25, 25, 25, 25, 25, 2, 25, 25,
        5, 25
    };
    if (vd < 0)
        return -1;
    if (vd < 14)
        return vd; /* internal tuner/decoder types are not ICE vds */
    if (vd >= 0x22)
        return 25;
    return map[vd];
}

/* Kernel source id at ndp_SRC_ConnectInfo+0x20 for an external video
 * device, via internal type -> table A index -> switch s_input index. */
static inline int oa_source_kernel_id(int vd)
{
    int viu = oa_source_viu_type(vd);
    switch (viu) {
    case 14: return 12;
    case 15: return 13;
    case 16: return 14;
    case 17: return 15;
    default: return -1;
    }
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
