/* AutoInstallationMenuDialog catalogue + SearchType dispatch.
 * Recovered from initialiseFields @0xe888f8, onSelectPress
 * @0xe88818 and doNavigateAutoInstallationMenu @0xd25fbc (aurora
 * MD5 64c252340d3af6c5d66072611b7bad7a). Four type-4 button items:
 *   0x56 terrestrial/digital (always; SEARCH_TYPE_TERRESTRIAL, or
 *     DIGITAL_STR when neither feature flag set, DIXONS-eng literal
 *     "Digital Aerial")
 *   0x59 cable (flag this+0x4ac; SEARCH_TYPE_CABLE / "Digital Cable")
 *   0x57 analogue (flag this+0x4ae; ANALOGUE_STR)
 *   0x5d satellite (flag this+0x4ad; SATELLITE_SEARCH)
 * Order: [0x59?, 0x57?, 0x56] when country==0x1b or (UPC country &&
 * preferred DVB-C network==0xc), else [0x56, 0x59?, 0x57?]; 0x5d
 * always last when present. Select ends the dialog with the item
 * id; the navigator maps ids to SearchType for
 * doNavigateAutoSearchDialog(type, 1): 0x56->0, 0x57->1, 0x58->2
 * (not in this menu), 0x59-> (preferred==1 || (country==0x1b &&
 * ZiggoUPC)) ? 6 : 3, 0x5d->7. Navigator gates on
 * DemoApp::checkActiveVcrTimer (bail) — modelled by consumers. */
#ifndef OPENAURORA_AUTO_SEARCH_H
#define OPENAURORA_AUTO_SEARCH_H

#include <stddef.h>

typedef struct {
    int id;
    const char *label; /* lookup key, or literal when is_literal */
    int is_literal;
} oa_auto_search_row;

typedef struct {
    int f_cable;       /* this+0x4ac */
    int f_satellite;   /* this+0x4ad */
    int f_analogue;    /* this+0x4ae */
    int dixons_eng;    /* DIXONS customer + eng (literal overrides) */
    int country;       /* NovoCountrySetting::getCountry */
    int upc_country;   /* UserPreferences::isUPCNetworkCountry */
    int preferred_dvbc;/* getPreferredDvbcNetwork (ordering check) */
} oa_auto_search_flags;

/* Ordered rows. Defaults for consumers: all features present. */
int oa_auto_search_flags_default(oa_auto_search_flags *out);
int oa_auto_search_resolve(const oa_auto_search_flags *flags,
                           oa_auto_search_row *out, unsigned max);

/* Navigator SearchType mapping; -1 for unknown ids. */
int oa_auto_search_type_for_id(int item_id, int preferred_dvbc_network,
                               int country, int ziggo_upc_enabled);

#endif /* OPENAURORA_AUTO_SEARCH_H */
