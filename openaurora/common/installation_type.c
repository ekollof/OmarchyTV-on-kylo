/* InstallationType values; see installation_type.h. */
#include "openaurora/installation_type.h"

const char *oa_inst_type_name(int installation_type)
{
    switch (installation_type) {
    case 1:
        return "FASTSCAN_ANTENNA";
    case OA_INST_TYPE_GENERIC:
        return "GENERIC";
    case OA_INST_TYPE_ANTENNA_INSTALL:
        return "ANTENNA_INSTALL";
    case OA_INST_TYPE_FRANSAT:
    case OA_INST_TYPE_FRANSAT_ALT:
        return "FRANSAT";
    case OA_INST_TYPE_FASTSCAN:
        return "FRANSAT_OP_FASTSCAN";
    case 14:
        return "SEARCH_TYPE_5";
    case OA_INST_TYPE_CABLE:
        return "CABLE";
    case OA_INST_TYPE_CABLE_NETWORK:
        return "CABLE_NETWORK";
    case OA_INST_TYPE_POLSAT_A:
    case OA_INST_TYPE_POLSAT_B:
        return "POLSAT";
    case 15:
        return "KEY211_A";
    default:
        return "";
    }
}

int oa_inst_type_search_type(int installation_type)
{
    switch (installation_type) {
    case OA_INST_TYPE_GENERIC:
        return 0;
    case OA_INST_TYPE_CABLE:
        return 3;
    case 14:
        return 5;
    case OA_INST_TYPE_CABLE_NETWORK:
        return 6;
    default:
        return -1;
    }
}

int oa_inst_type_for_search_type(int search_type)
{
    switch (search_type) {
    case 0:
        return OA_INST_TYPE_GENERIC;
    case 3:
        return OA_INST_TYPE_CABLE;
    case 5:
        return 14;
    case 6:
        return OA_INST_TYPE_CABLE_NETWORK;
    default:
        return -1;
    }
}
