/* NetworkInstallationMenuDialog catalogue + dispatch.
 * Recovered from initialiseFields @0xdba92c and
 * doNavigateNetworkSearchDialog @0xd261cc (aurora MD5
 * 64c252340d3af6c5d66072611b7bad7a). Three type-4 items:
 *   0x56 terrestrial network search (SEARCH_TYPE_TERRESTRIAL,
 *     DIXONS-eng literal "Digital Aerial") -> SearchType 5
 *   0x59 cable network search (SEARCH_TYPE_CABLE, literal
 *     "Digital Cable") -> SearchType 6
 *   0x5e satellite (raw string "SATELLITE") -> manual search
 *     dialog (false,true), or a satellite-configuration warning
 *     when the navigator's (this+0x14) vt+0x50 check fails.
 * The satellite row appears only when both satellite-info queries
 * (vt+0x8 / vt+0x30 on the (this+0x4a0)+0x314 object) return true;
 * modelled here as two flag inputs. Navigator gates on
 * checkActiveVcrTimer and uses menu id 0x23. */
#ifndef OPENAURORA_NETWORK_SEARCH_H
#define OPENAURORA_NETWORK_SEARCH_H

#include <stddef.h>

typedef struct {
    int id;
    const char *label;
    int is_literal;
} oa_network_search_row;

typedef struct {
    int dixons_eng;
    int sat_flag_a; /* first satellite-info query */
    int sat_flag_b; /* second satellite-info query */
} oa_network_search_flags;

int oa_network_search_flags_default(oa_network_search_flags *out);
int oa_network_search_resolve(const oa_network_search_flags *flags,
                              oa_network_search_row *out, unsigned max);

/* Navigator dispatch kinds. */
enum {
    OA_NS_ACT_NONE = 0,
    OA_NS_ACT_AUTO_SEARCH, /* doNavigateAutoSearchDialog(type,1) */
    OA_NS_ACT_SAT_MANUAL,  /* doNavigateManualSearchMenu(false,true) */
    OA_NS_ACT_SAT_WARNING, /* displaySatelliteConfigurationWarning */
};

/* Map a selected item id to a navigator action; *search_type set
 * for OA_NS_ACT_AUTO_SEARCH. satellite_ready models the navigator's
 * vt+0x50 check for the 0x5e arm. */
int oa_network_search_action(int item_id, int satellite_ready,
                             int *search_type);

#endif /* OPENAURORA_NETWORK_SEARCH_H */
