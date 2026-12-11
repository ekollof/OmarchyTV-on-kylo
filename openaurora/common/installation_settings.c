/* InstallationSettingsMenuDialog catalogue; see header. */
#include "openaurora/installation_settings.h"

#include <errno.h>

static int present(const oa_installation_settings_flags *f, int slot)
{
    if (slot == 0)
        return f->demo_predicate && f->f_4b7;
    return f->f_4c8;
}

int oa_installation_settings_flags_default(
    oa_installation_settings_flags *out)
{
    if (!out)
        return -EINVAL;
    out->demo_predicate = 1;
    out->f_4b7 = 1;
    out->f_4c8 = 1;
    return 0;
}

int oa_installation_settings_resolve(
    int slot, const oa_installation_settings_flags *flags, int current0,
    int current1, oa_installation_settings_row *out)
{
    static const oa_installation_settings_row cat[] = {
        { 0, "STANDBY_SEARCH_STR", "OFF", "ON", 0, "m_standby_search" },
        { 1, "DYNAMIC_CHANNEL_UPDATE_STR", "DISABLED", "ENABLED", 0,
          "m_dynamic_channel_update" },
    };
    if (!flags || !out || slot < 0 || slot >= OA_INSTALLATION_SETTINGS_SLOTS)
        return -EINVAL;
    if (!present(flags, slot))
        return -ENOENT;
    *out = cat[slot];
    out->current = slot == 0 ? (current0 != 0) : (current1 != 0);
    return 0;
}

int oa_installation_settings_visible_count(
    const oa_installation_settings_flags *flags)
{
    int n = 0;
    if (!flags)
        return -EINVAL;
    for (int slot = 0; slot < OA_INSTALLATION_SETTINGS_SLOTS; slot++)
        if (present(flags, slot))
            n++;
    return n;
}

int oa_installation_settings_visible_slot(
    const oa_installation_settings_flags *flags, unsigned visible_index)
{
    if (!flags)
        return -1;
    for (int slot = 0; slot < OA_INSTALLATION_SETTINGS_SLOTS; slot++) {
        if (!present(flags, slot))
            continue;
        if (visible_index == 0)
            return slot;
        visible_index--;
    }
    return -1;
}
