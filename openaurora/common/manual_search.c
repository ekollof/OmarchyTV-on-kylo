/* ManualInstallationDialog catalogue; see manual_search.h. */
#include "openaurora/manual_search.h"

#include <errno.h>

static int push(oa_manual_search_row *out, unsigned max, unsigned *n,
                int id, const char *label, int is_literal)
{
    if (*n >= max)
        return 0;
    out[*n].id = id;
    out[*n].label = label;
    out[*n].is_literal = is_literal;
    (*n)++;
    return 1;
}

static void terrestrial(const oa_manual_search_flags *f,
                        oa_manual_search_row *out, unsigned max,
                        unsigned *n)
{
    if (f->dixons_eng)
        push(out, max, n, 0, "Digital Aerial", 1);
    else
        push(out, max, n, 0, "SEARCH_TYPE_TERRESTRIAL", 0);
}

static void cable(const oa_manual_search_flags *f,
                  oa_manual_search_row *out, unsigned max, unsigned *n)
{
    if (f->dixons_eng)
        push(out, max, n, 1, "Digital Cable", 1);
    else
        push(out, max, n, 1, "SEARCH_TYPE_CABLE", 0);
}

int oa_manual_search_box_a(const oa_manual_search_flags *flags,
                           oa_manual_search_row *out, unsigned max)
{
    unsigned n = 0;
    const oa_manual_search_flags *f = flags;
    if (!f || !out)
        return -EINVAL;
    if (f->fine_tune) {
        push(out, max, &n, 3, "SATELLITE_SEARCH", 0);
        return (int)n;
    }
    if (!f->f_116 && !f->f_115) {
        push(out, max, &n, 0, "DIGITAL_STR", 0);
        return (int)n;
    }
    if (!f->f_116) {
        terrestrial(f, out, max, &n);
        if (f->f_a6d7)
            push(out, max, &n, 3, "SATELLITE_SEARCH", 0);
    } else {
        if (!f->f_a6da) {
            if (f->f_a705)
                push(out, max, &n, 2, "ANALOGUE_STR", 0);
        } else {
            terrestrial(f, out, max, &n);
        }
        if (f->f_a6d9)
            cable(f, out, max, &n);
    }
    if (f->f_115 && f->f_a6d7)
        push(out, max, &n, 3, "SATELLITE_SEARCH", 0);
    if (f->f_a705 && f->f_a6da)
        push(out, max, &n, 2, "ANALOGUE_STR", 0);
    return (int)n;
}

int oa_manual_search_box_b(oa_manual_search_row *out, unsigned max)
{
    unsigned n = 0;
    if (!out)
        return -EINVAL;
    push(out, max, &n, 0, "C_BAND_STR", 0);
    push(out, max, &n, 1, "S_BAND_STR", 0);
    return (int)n;
}

int oa_manual_search_box_c(const oa_manual_search_flags *flags,
                           oa_manual_search_row *out, unsigned max)
{
    unsigned n = 0;
    if (!flags || !out)
        return -EINVAL;
    push(out, max, &n, 1, "BG_STR", 0);
    push(out, max, &n, 2, "I_STR", 0);
    push(out, max, &n, 3, "DK_STR", 0);
    if (flags->philips_or_mb100) {
        push(out, max, &n, 4, "L_STR", 0);
        push(out, max, &n, 5, "LP_STR", 0);
    }
    return (int)n;
}

int oa_manual_search_box_d(oa_manual_search_row *out, unsigned max)
{
    static const struct { int id; const char *label; } rows[] = {
        { 0xc, "AUTO" }, { 5, "16 QAM" }, { 6, "32 QAM" },
        { 7, "64 QAM" }, { 8, "128 QAM" }, { 9, "256 QAM" },
    };
    unsigned n = 0;
    unsigned i;
    if (!out)
        return -EINVAL;
    for (i = 0; i < sizeof rows / sizeof rows[0]; i++)
        push(out, max, &n, rows[i].id, rows[i].label, 1);
    return (int)n;
}

int oa_manual_search_box_e(oa_manual_search_row *out, unsigned max)
{
    unsigned n = 0;
    if (!out)
        return -EINVAL;
    push(out, max, &n, 0, "DISABLED", 0);
    push(out, max, &n, 1, "ENABLED", 0);
    return (int)n;
}

int oa_manual_search_initial_selection(int type, int config_failed,
                                       const oa_manual_search_flags *flags)
{
    if (!flags)
        return -EINVAL;
    if (config_failed) {
        /* LAB_315c: set only for satellite-capable fine-tune. */
        return (flags->f_a6d7 && flags->fine_tune) ? 3 : -1;
    }
    if (type == 8)
        return flags->f_a705 ? 2 : 0;
    if (type < 9) {
        if (type == 2)
            return flags->f_a6d7 ? 3 : 0;
        if (type == 4) {
            if (!flags->f_a6da)
                return 2;
            /* a6da set: sel stays 1 only when a6d9; otherwise the
             * vendor fallthrough stores 0. */
            return flags->f_a6d9 ? 1 : 0;
        }
        if (type == 1)
            return 0;
        /* LAB_3102 default */
        return (flags->f_a6d7 && flags->fine_tune) ? 3 : -1;
    }
    if (type == 0x20 || type == 0x22)
        return flags->f_a6d7 ? 3 : 0;
    if (type == 0x10 || type == 0x11)
        return 0;
    return (flags->f_a6d7 && flags->fine_tune) ? 3 : -1;
}

int oa_manual_search_finetune_opens(int state48_is_zero, int service_type,
                                    int flag8c_is_zero)
{
    return state48_is_zero && service_type == 0xff && flag8c_is_zero;
}
