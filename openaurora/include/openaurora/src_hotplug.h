#ifndef OPENAURORA_SRC_HOTPLUG_H
#define OPENAURORA_SRC_HOTPLUG_H

#define OA_SRC_HOTPLUG_COUNT 5

/* Device-layer provider for the recovered DEV_SRC_HDMIHotPlug task.
 * descriptor() returns 1 and fills pin/active when the GPIO description
 * exists, 0 when it is absent. The caller owns all hardware access. */
typedef struct {
    void *ud;
    int (*descriptor)(void *ud, int gpio_id, int *pin, int *active);
    int (*get_level)(void *ud, int pin, int *level);
    void (*set_level)(void *ud, int pin, int level);
    void (*delay_ms)(void *ud, unsigned ms);
    void (*log)(void *ud, const char *fmt, ...);
    /* Used by DEV_SRC_HDMIHotPlugCtrl (0x008fc898). */
    int (*clr_ratio)(void *ud, int port);
    int (*rxclk)(void *ud, int port, int on);
} oa_src_hotplug_ops;

/* Runs the one-shot inactive -> 500 ms -> active pulse over GPIO IDs
 * 204,205,206,207,193 and reads MHL CD sense (192). Returns the number of
 * present hotplug descriptors toggled, or -1 for a missing required op. */
int oa_src_hdmi_hotplug_pulse(const oa_src_hotplug_ops *ops);

/* DEV_SRC_HDMIHotPlugCtrl @0x008fc898 (configuration-input event path,
 * called by _ice_CheckHdmiPlugStatus on a 0->1 HPD transition when the
 * changed port is the active HDMI source).
 *
 * viu is the internal PLAT_VIU type (14..17; 14 uses the MHL 192 check):
 *   1. NDAL_VideoExt_Set_HDMI_ClrRatioScramble(port)
 *   2. descriptor(204+port); missing -> log and return
 *   3. enable != 0: delay 100 ms, set HPD active, log
 *      enable == 0: PLAT_VIN_SetHDMIClkByPort(port,1) (rxclk),
 *                   set HPD inactive, log
 * Returns 0 for handled/absent cases, -1 for invalid required ops. */
int oa_src_hdmi_hotplug_ctrl(const oa_src_hotplug_ops *ops, int viu,
                             int enable);

#endif
