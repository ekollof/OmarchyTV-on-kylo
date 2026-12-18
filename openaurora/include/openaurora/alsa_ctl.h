/* ALSA control enumeration and by-name access shared by the
 * audio-source HAL (card 0 writes) and oa-alsactl. The TV's
 * ALSA 1.0.29 library needs two-pass element enumeration (a
 * single snd_ctl_elem_list call leaves used==0). No alsa-lib
 * headers are exposed here: handles are opaque and element
 * snapshots are plain data. */
#ifndef OPENAURORA_ALSA_CTL_H
#define OPENAURORA_ALSA_CTL_H

enum {
    OA_ALSA_CTL_BOOLEAN = 1,
    OA_ALSA_CTL_INTEGER = 2,
    OA_ALSA_CTL_ENUMERATED = 3,
    OA_ALSA_CTL_BYTES = 4,
    OA_ALSA_CTL_IEC958 = 5,
    OA_ALSA_CTL_INTEGER64 = 6
};

#define OA_ALSA_CTL_MAX_COUNT 64
#define OA_ALSA_CTL_LABEL_MAX 32

typedef struct oa_alsa_ctl oa_alsa_ctl;

/* One control snapshot for foreach callbacks. Arrays are capped
 * at OA_ALSA_CTL_MAX_COUNT entries; count carries the true
 * channel count. Valid only during the callback. */
typedef struct {
    const char *name;
    unsigned index;
    int type; /* OA_ALSA_CTL_* */
    unsigned count;
    long ival[OA_ALSA_CTL_MAX_COUNT];
    long long i64val[OA_ALSA_CTL_MAX_COUNT];
    unsigned char bytes[256];
    unsigned char iec958[32];
    long imin, imax; /* INTEGER only */
    char label[OA_ALSA_CTL_MAX_COUNT][OA_ALSA_CTL_LABEL_MAX];
} oa_alsa_ctl_elem;

typedef int (*oa_alsa_ctl_cb)(void *ud, const oa_alsa_ctl_elem *e);

/**
 * @brief Open an ALSA control handle for a card.
 * @param card Card specifier ("hw:0", "hw:2", ...).
 * @return Handle, or NULL on failure.
 */
oa_alsa_ctl *oa_alsa_ctl_open(const char *card);

/**
 * @brief Close a handle from oa_alsa_ctl_open.
 * @param h Handle (may be NULL).
 */
void oa_alsa_ctl_close(oa_alsa_ctl *h);

/**
 * @brief Visit every control on the card, in list order.
 * @param h Open handle.
 * @param cb Callback per element; nonzero stops iteration.
 * @param ud Callback user data.
 * @return 0 on completion, negative ALSA error on failure.
 */
int oa_alsa_ctl_foreach(oa_alsa_ctl *h, oa_alsa_ctl_cb cb, void *ud);

/**
 * @brief Set all channels of a control to one value.
 * @param h Open handle.
 * @param name Control name.
 * @param index Control index.
 * @param value Integer/boolean/enumerated value.
 * @return 0 on success, negative on failure.
 */
int oa_alsa_ctl_set(oa_alsa_ctl *h, const char *name, unsigned index, long value);

/**
 * @brief Set the first nvalues channels of a control (read-modify-write).
 * @param h Open handle.
 * @param name Control name.
 * @param index Control index.
 * @param values Values to write.
 * @param nvalues Number of values (must not exceed channel count).
 * @return 0 on success, negative on failure.
 */
int oa_alsa_ctl_set_values(oa_alsa_ctl *h, const char *name, unsigned index, const long *values,
                           unsigned nvalues);

/**
 * @brief Write a BYTES control.
 * @param h Open handle.
 * @param name Control name.
 * @param index Control index.
 * @param data Bytes to write.
 * @param n Byte count.
 * @return 0 on success, negative on failure.
 */
int oa_alsa_ctl_set_bytes(oa_alsa_ctl *h, const char *name, unsigned index,
                          const unsigned char *data, unsigned n);

/**
 * @brief Open, set index 0 of a named control, close (HAL helper).
 * @param card Card specifier.
 * @param name Control name.
 * @param value Value broadcast to all channels.
 * @return 0 on success, -1 on failure.
 */
int oa_alsa_ctl_set_by_name(const char *card, const char *name, long value);

#endif
