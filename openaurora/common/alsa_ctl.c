#define _POSIX_C_SOURCE 200809L
#include "openaurora/alsa_ctl.h"

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* libasound surface, declared directly: module builds have no
 * ALSA headers (oa-alsactl borrows the host's via -idirafter).
 * Types are opaque; enum values are the stable alsa-lib ones. */
typedef struct snd_ctl snd_ctl_t;
typedef struct snd_ctl_elem_list snd_ctl_elem_list_t;
typedef struct snd_ctl_elem_id snd_ctl_elem_id_t;
typedef struct snd_ctl_elem_info snd_ctl_elem_info_t;
typedef struct snd_ctl_elem_value snd_ctl_elem_value_t;
/* Standard alsa-lib layout (snd_aes_iec958_t in asoundlib.h). */
struct snd_aes_iec958 {
    unsigned char status[24];
    unsigned char subcode[3];
    unsigned char pad;
    unsigned int stream;
};
typedef struct snd_aes_iec958 snd_aes_iec958_t;

extern int snd_ctl_open(snd_ctl_t **ctl, const char *name, int mode);
extern int snd_ctl_close(snd_ctl_t *ctl);
extern int snd_ctl_elem_list_malloc(snd_ctl_elem_list_t **list);
extern void snd_ctl_elem_list_free(snd_ctl_elem_list_t *list);
extern int snd_ctl_elem_list(snd_ctl_t *ctl, snd_ctl_elem_list_t *list);
extern unsigned snd_ctl_elem_list_get_count(const snd_ctl_elem_list_t *list);
extern unsigned snd_ctl_elem_list_get_used(const snd_ctl_elem_list_t *list);
extern int snd_ctl_elem_list_alloc_space(snd_ctl_elem_list_t *list, unsigned count);
extern void snd_ctl_elem_list_set_offset(snd_ctl_elem_list_t *list, unsigned offset);
extern int snd_ctl_elem_list_get_id(const snd_ctl_elem_list_t *list, unsigned n,
                                    snd_ctl_elem_id_t *id);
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
extern long snd_ctl_elem_info_get_min(const snd_ctl_elem_info_t *info);
extern long snd_ctl_elem_info_get_max(const snd_ctl_elem_info_t *info);
extern void snd_ctl_elem_info_set_item(snd_ctl_elem_info_t *info, unsigned n);
extern const char *snd_ctl_elem_info_get_item_name(const snd_ctl_elem_info_t *info);
extern int snd_ctl_elem_value_malloc(snd_ctl_elem_value_t **val);
extern void snd_ctl_elem_value_free(snd_ctl_elem_value_t *val);
extern void snd_ctl_elem_value_set_id(snd_ctl_elem_value_t *val, const snd_ctl_elem_id_t *id);
extern int snd_ctl_elem_read(snd_ctl_t *ctl, snd_ctl_elem_value_t *val);
extern int snd_ctl_elem_write(snd_ctl_t *ctl, snd_ctl_elem_value_t *val);
extern long snd_ctl_elem_value_get_integer(const snd_ctl_elem_value_t *val, unsigned k);
extern long long snd_ctl_elem_value_get_integer64(const snd_ctl_elem_value_t *val, unsigned k);
extern unsigned snd_ctl_elem_value_get_enumerated(const snd_ctl_elem_value_t *val, unsigned k);
extern const unsigned char *snd_ctl_elem_value_get_bytes(const snd_ctl_elem_value_t *val);
extern void snd_ctl_elem_value_get_iec958(const snd_ctl_elem_value_t *val, snd_aes_iec958_t *res);
extern void snd_ctl_elem_value_set_integer(snd_ctl_elem_value_t *val, unsigned k, long v);
extern void snd_ctl_elem_value_set_enumerated(snd_ctl_elem_value_t *val, unsigned k, unsigned v);
extern void snd_ctl_elem_set_bytes(snd_ctl_elem_value_t *val, void *data, size_t bytes);

struct oa_alsa_ctl {
    snd_ctl_t *ctl;
};

/**
 * @brief Open an ALSA control handle for a card.
 * @param card Card specifier ("hw:0", "hw:2", ...).
 * @return Handle, or NULL on failure.
 */
oa_alsa_ctl *oa_alsa_ctl_open(const char *card)
{
    oa_alsa_ctl *h;
    /* Stock vendor config defines the default devices. */
    (void)setenv("ALSA_CONFIG_PATH", "/vendor/etc/alsa.conf", 0);
    h = calloc(1, sizeof *h);
    if (!h)
        return NULL;
    if (snd_ctl_open(&h->ctl, card, 0) < 0) {
        free(h);
        return NULL;
    }
    return h;
}

/**
 * @brief Close a handle from oa_alsa_ctl_open.
 * @param h Handle (may be NULL).
 */
void oa_alsa_ctl_close(oa_alsa_ctl *h)
{
    if (!h)
        return;
    if (h->ctl)
        snd_ctl_close(h->ctl);
    free(h);
}

/* Two-pass enumeration: the first call reports the total,
 * alloc_space makes room, the second fills the used entries.
 * A single call leaves used==0 on the TV's ALSA 1.0.29. */
static int load_ids(snd_ctl_t *ctl, snd_ctl_elem_list_t **out)
{
    snd_ctl_elem_list_t *list = NULL;
    unsigned total;
    *out = NULL;
    if (snd_ctl_elem_list_malloc(&list) < 0)
        return -ENOMEM;
    if (snd_ctl_elem_list(ctl, list) < 0) {
        int rc = -EIO;
        snd_ctl_elem_list_free(list);
        return rc;
    }
    total = snd_ctl_elem_list_get_count(list);
    if (total && snd_ctl_elem_list_alloc_space(list, total) >= 0) {
        snd_ctl_elem_list_set_offset(list, 0);
        (void)snd_ctl_elem_list(ctl, list);
    }
    *out = list;
    return 0;
}

/* Find one element id by name+index. Caller frees via id_free. */
static int find_id(snd_ctl_t *ctl, const char *name, unsigned index, snd_ctl_elem_id_t **out)
{
    snd_ctl_elem_list_t *list = NULL;
    unsigned count;
    *out = NULL;
    if (load_ids(ctl, &list) < 0)
        return -1;
    count = snd_ctl_elem_list_get_used(list);
    for (unsigned i = 0; i < count; i++) {
        snd_ctl_elem_id_t *id = NULL;
        if (snd_ctl_elem_id_malloc(&id) < 0)
            continue;
        snd_ctl_elem_list_get_id(list, i, id);
        if (!strcmp(snd_ctl_elem_id_get_name(id), name) && snd_ctl_elem_id_get_index(id) == index) {
            snd_ctl_elem_list_free(list);
            *out = id;
            return 0;
        }
        snd_ctl_elem_id_free(id);
    }
    snd_ctl_elem_list_free(list);
    return -1;
}

/**
 * @brief Visit every control on the card, in list order.
 * @param h Open handle.
 * @param cb Callback per element; nonzero stops iteration.
 * @param ud Callback user data.
 * @return 0 on completion, negative ALSA error on failure.
 */
int oa_alsa_ctl_foreach(oa_alsa_ctl *h, oa_alsa_ctl_cb cb, void *ud)
{
    snd_ctl_elem_list_t *list = NULL;
    snd_ctl_elem_info_t *info = NULL;
    snd_ctl_elem_value_t *val = NULL;
    oa_alsa_ctl_elem e;
    int rc = -1;
    if (!h || !cb)
        return -EINVAL;
    rc = load_ids(h->ctl, &list);
    if (rc < 0)
        return rc;
    if (snd_ctl_elem_info_malloc(&info) < 0 || snd_ctl_elem_value_malloc(&val) < 0) {
        rc = -ENOMEM;
        goto out;
    }
    {
        unsigned count = snd_ctl_elem_list_get_used(list);
        for (unsigned i = 0; i < count; i++) {
            snd_ctl_elem_id_t *id = NULL;
            if (snd_ctl_elem_id_malloc(&id) < 0)
                continue;
            snd_ctl_elem_list_get_id(list, i, id);
            memset(&e, 0, sizeof e);
            e.name = snd_ctl_elem_id_get_name(id);
            e.index = snd_ctl_elem_id_get_index(id);
            snd_ctl_elem_info_set_id(info, id);
            snd_ctl_elem_value_set_id(val, id);
            if (snd_ctl_elem_info(h->ctl, info) == 0 && snd_ctl_elem_read(h->ctl, val) == 0) {
                int type = snd_ctl_elem_info_get_type(info);
                unsigned n = snd_ctl_elem_info_get_count(info);
                unsigned lim = n < OA_ALSA_CTL_MAX_COUNT ? n : OA_ALSA_CTL_MAX_COUNT;
                e.type = type;
                e.count = n;
                if (type == OA_ALSA_CTL_INTEGER || type == OA_ALSA_CTL_BOOLEAN) {
                    for (unsigned k = 0; k < lim; k++)
                        e.ival[k] = snd_ctl_elem_value_get_integer(val, k);
                    if (type == OA_ALSA_CTL_INTEGER) {
                        e.imin = snd_ctl_elem_info_get_min(info);
                        e.imax = snd_ctl_elem_info_get_max(info);
                    }
                } else if (type == OA_ALSA_CTL_ENUMERATED) {
                    for (unsigned k = 0; k < lim; k++) {
                        unsigned v = snd_ctl_elem_value_get_enumerated(val, k);
                        const char *label = NULL;
                        e.ival[k] = (long)v;
                        /* Vendor driver fills item names only on a
                         * second info read after set_item. */
                        snd_ctl_elem_info_set_item(info, v);
                        if (snd_ctl_elem_info(h->ctl, info) >= 0)
                            label = snd_ctl_elem_info_get_item_name(info);
                        if (label)
                            snprintf(e.label[k], sizeof e.label[k], "%s", label);
                    }
                } else if (type == OA_ALSA_CTL_BYTES) {
                    const unsigned char *b = snd_ctl_elem_value_get_bytes(val);
                    unsigned nb = n < sizeof e.bytes ? n : sizeof e.bytes;
                    memcpy(e.bytes, b, nb);
                } else if (type == OA_ALSA_CTL_IEC958) {
                    snd_aes_iec958_t iec;
                    snd_ctl_elem_value_get_iec958(val, &iec);
                    memcpy(e.iec958, iec.status, sizeof iec.status);
                } else if (type == OA_ALSA_CTL_INTEGER64) {
                    for (unsigned k = 0; k < lim; k++)
                        e.i64val[k] = snd_ctl_elem_value_get_integer64(val, k);
                }
                if (cb(ud, &e) != 0) {
                    snd_ctl_elem_id_free(id);
                    rc = 0;
                    goto out;
                }
            }
            snd_ctl_elem_id_free(id);
        }
    }
    rc = 0;
out:
    if (info)
        snd_ctl_elem_info_free(info);
    if (val)
        snd_ctl_elem_value_free(val);
    if (list)
        snd_ctl_elem_list_free(list);
    return rc;
}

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
                           unsigned nvalues)
{
    snd_ctl_elem_id_t *id = NULL;
    snd_ctl_elem_info_t *info = NULL;
    snd_ctl_elem_value_t *val = NULL;
    int rc = -1;
    if (!h || !name || !values)
        return -EINVAL;
    if (find_id(h->ctl, name, index, &id) < 0)
        return -1;
    if (snd_ctl_elem_info_malloc(&info) < 0 || snd_ctl_elem_value_malloc(&val) < 0) {
        rc = -ENOMEM;
        goto out;
    }
    snd_ctl_elem_info_set_id(info, id);
    snd_ctl_elem_value_set_id(val, id);
    rc = snd_ctl_elem_info(h->ctl, info);
    if (rc >= 0) {
        int type = snd_ctl_elem_info_get_type(info);
        unsigned count = snd_ctl_elem_info_get_count(info);
        if (nvalues > count) {
            rc = -EINVAL;
        } else if (type != OA_ALSA_CTL_INTEGER && type != OA_ALSA_CTL_BOOLEAN &&
                   type != OA_ALSA_CTL_ENUMERATED) {
            rc = -ENOTSUP;
        } else if ((rc = snd_ctl_elem_read(h->ctl, val)) >= 0) {
            for (unsigned i = 0; i < nvalues; i++) {
                if (type == OA_ALSA_CTL_ENUMERATED)
                    snd_ctl_elem_value_set_enumerated(val, i, (unsigned)values[i]);
                else
                    snd_ctl_elem_value_set_integer(val, i, values[i]);
            }
            rc = snd_ctl_elem_write(h->ctl, val);
        }
    }
out:
    if (info)
        snd_ctl_elem_info_free(info);
    if (val)
        snd_ctl_elem_value_free(val);
    snd_ctl_elem_id_free(id);
    return rc;
}

/**
 * @brief Set all channels of a control to one value.
 * @param h Open handle.
 * @param name Control name.
 * @param index Control index.
 * @param value Integer/boolean/enumerated value.
 * @return 0 on success, negative on failure.
 */
int oa_alsa_ctl_set(oa_alsa_ctl *h, const char *name, unsigned index, long value)
{
    snd_ctl_elem_id_t *id = NULL;
    snd_ctl_elem_info_t *info = NULL;
    snd_ctl_elem_value_t *val = NULL;
    int rc = -1;
    if (!h || !name)
        return -EINVAL;
    if (find_id(h->ctl, name, index, &id) < 0)
        return -1;
    if (snd_ctl_elem_info_malloc(&info) < 0 || snd_ctl_elem_value_malloc(&val) < 0) {
        rc = -ENOMEM;
        goto out;
    }
    snd_ctl_elem_info_set_id(info, id);
    snd_ctl_elem_value_set_id(val, id);
    rc = snd_ctl_elem_info(h->ctl, info);
    if (rc >= 0) {
        int type = snd_ctl_elem_info_get_type(info);
        unsigned count = snd_ctl_elem_info_get_count(info);
        if (type == OA_ALSA_CTL_INTEGER || type == OA_ALSA_CTL_BOOLEAN) {
            for (unsigned i = 0; i < count; i++)
                snd_ctl_elem_value_set_integer(val, i, value);
        } else if (type == OA_ALSA_CTL_ENUMERATED) {
            for (unsigned i = 0; i < count; i++)
                snd_ctl_elem_value_set_enumerated(val, i, (unsigned)value);
        } else {
            rc = -ENOTSUP;
        }
    }
    if (rc >= 0)
        rc = snd_ctl_elem_write(h->ctl, val);
out:
    if (info)
        snd_ctl_elem_info_free(info);
    if (val)
        snd_ctl_elem_value_free(val);
    snd_ctl_elem_id_free(id);
    return rc;
}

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
                          const unsigned char *data, unsigned n)
{
    snd_ctl_elem_id_t *id = NULL;
    snd_ctl_elem_value_t *val = NULL;
    int rc = -1;
    if (!h || !name || !data)
        return -EINVAL;
    if (find_id(h->ctl, name, index, &id) < 0)
        return -1;
    if (snd_ctl_elem_value_malloc(&val) < 0) {
        rc = -ENOMEM;
        goto out;
    }
    snd_ctl_elem_value_set_id(val, id);
    snd_ctl_elem_set_bytes(val, (void *)data, n);
    rc = snd_ctl_elem_write(h->ctl, val);
out:
    if (val)
        snd_ctl_elem_value_free(val);
    snd_ctl_elem_id_free(id);
    return rc;
}

/**
 * @brief Open, set index 0 of a named control, close (HAL helper).
 * @param card Card specifier.
 * @param name Control name.
 * @param value Value broadcast to all channels.
 * @return 0 on success, -1 on failure.
 */
int oa_alsa_ctl_set_by_name(const char *card, const char *name, long value)
{
    oa_alsa_ctl *h = oa_alsa_ctl_open(card);
    int rc;
    if (!h)
        return -1;
    rc = oa_alsa_ctl_set(h, name, 0, value);
    oa_alsa_ctl_close(h);
    return rc < 0 ? -1 : 0;
}
