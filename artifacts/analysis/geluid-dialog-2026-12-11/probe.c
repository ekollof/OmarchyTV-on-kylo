/* Offline probe: dut translations + font7 advances for Geluid strings. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "openaurora/langprofile.h"
#include "openaurora/font_pack.h"
#include "openaurora/font_bitmap.h"
#include "openaurora/font_text.h"

static const char *keys[] = {
    "OFF", "ON", "SATELLITE",
    "TKGS_START_UPDATE", "TKGS_OPERATING_MODE", "TKGS_UPDATE_FREQ",
    "TKGS_PREFERRED_LIST", "TKGS_RESET_LIST_VERSION",
    "TKGS_AUTOMOTIC", "TKGS_CUSTOMIZABLE", "TKGS_OFF",
    "PARENTAL_CONTROL", "SYSTEM_INFORMATION", "RECEPTION_INFORMATION",
    "CAS_MODULE", "UPGRADE", "NEW_PIN", "CONFIRM_PIN",
    "SATELLITE_LIST", "ANTENNA_INSTALLATION", "SATCODX",
    "SATELLITE_TUNER_CONFIGURATION", "WEST", "EAST",
    "ANTENNA_TYPE", "ANTENNA_TYPE_DIRECT", "ANTENNA_TYPE_UNICABLE",
    "ANTENNA_TYPE_DISEQC_SWITCH", "VERSION", "DISEQC_VERSION_1_0",
    "DISEQC_VERSION_1_1", "SINGLE", "DUAL",
    "ONE_RECORDING_AT_A_TIME", "TWO_RECORDINGS_ALLOWED",
    "UPLOAD_SATCODX", "DOWNLOAD_SATCODX",
    "DISEQC_SWITCH", "SATELLITE_POSITION_1", "SATELLITE_POSITION_2",
    "USER_BAND", "BAND_FREQ", "STANDARD", "NONE",
    "TRANSPONDER_LIST_TITLE", "TRANSPONDER_FREQUENCY_LABEL",
    "TRANSPONDER_POLARISATION_LABEL", "TRANSPONDER_SYMBOL_RATE_LABEL",
    "CLEAR_SERVICES_PROMPT", "SERVICE_LIST_CLEARED_PROMPT",
    "AUTO_SEARCH", "WAIT_SEVERAL_MIN", "SCANNING_TRANSPONDER",
    "NO_CHAN_AVAILABLE", "LOADING_MEDIA_BROWSER_NO_DRIVE",
    "DVR_PLEASE_WAIT", "EXPORT_SUCCESS",
    "POLARISATION_HORIZONTAL", "POLARISATION_VERTICAL",
    "TRANSPONDER_RIGHT_SHORT", "TRANSPONDER_LEFT_SHORT",
    "SATELLITE_NAME_LABEL", "SATELLITE_POSITION_LABEL",
    "SATELLITE_REFERENCE_TP_LABEL", "TRANSPONDER_NOT_DEFINED",
    "FIRST_INSTALL_START_PROMPT_NO_TUNER", "FTI_RESET_TV_MSG_NO_TUNER",
    "FIRST_INSTALL_START_PROMPT_DVR", "FIRST_INSTALL_START_PROMPT",
    "FTI_RESET_TV_MSG", "AUTO", "Dolby Atmos", "Dolby Audio", "MODE", "SMART",
    "MOVIE", "MUSIC", "GENRE_CODE_NEWS", "DTS Virtual:X", "SPORT",
    "CINEMA", "STR_SRS", "Surround Sound", "SURROUND_SOUND",
    "BT_BLUETOOTH", "BT_AUDIO_LINK", "SOUND_OUTPUT", "DISPLAY", "TV",
    "SPDIF", "HDMI_ARC", "HEADPHONE_ONLY", "LINEOUT", "AVL", "NORMAL",
    "NIGHT", "SUBWOOFER", "DOLBY_DIGITAL_PREFER", "AUDIO_DELAY", "LPCM",
    "DOLBY_D", "DIGITAL_AUDIO_OUTPUT", "ADVANCE_SETTINGS",
    "EQUALIZER", "DYNAMIC_BASS", "BASS_GAIN", "DTS_DRC", "MONO", "STEREO",
    "DUAL_I", "DUAL_II", "SOUND_MODE", "PCM", "PASSTHROUGH", "DIGITAL_OUT",
    "HEADPHONE_LINEOUT", "HEADPHONE", "BALANCE", "RESET",
    "CONDITIONAL_ACCESS", "LANGUAGE", "PRIVACY", "PARENTAL_SETTINGS",
    "DATE_TIME_SETTINGS", "SOURCES", "ACCESSIBILITY", "Netflix",
    "PRIVACY_SETTINGS_SAMBA_ACR", "DEVICE_SETTINGS", "VOICE_ASSISTANT",
    "MORE_STR", "Instellingen voor gehandicapten", "Instellingen voor gehandicap",
    "Instellingen voor gehandic", "Instellingen voor gehandi",
    "Instellingen voor gehan", "Instellingen voor geha",
    "Instellingen voor geh", "Instellingen voor ge",
    "TKGS_SETTINGS_TITLE", "FRANSAT", "AUTO_SEARCH", "MANUAL_SEARCH",
    "NETWORK_SEARCH", "ANALOGUE_FINE_TUNE", "SATELLITE_SETTINGS",
    "INSTALLATION_SETTINGS", "CLEAR_SERVICE_LIST", "CHANGE_PIN_CODE",
    "NETWORK_LIST", "EXPORT_CHANNEL_LIST_TO_USB",
    "IMPORT_CHANNEL_LIST_FROM_USB", "POLSAT_HOME_TRANSPONDER",
    "SIGNAL_INFORMATION", "FIRST_TIME_INSTALLATION",
    "SPEECH", "FLAT_EQ", "CLASSIC", "USER", "ENABLED",
    "SIGNAL_INFORMATION", "DVB_T", "DVB_T2", "DVB_C", "DVB_S", "DVB_S2",
    "ANALOGUE_STR", "C_BAND_STR", "S_BAND_STR", "I_STR", "DK_STR",
    "LP_STR", "L_STR", "BG_STR", "CHAN_NUM",
    "TRANSPONDER_HORIZONTAL_LABEL", "TRANSPONDER_VERTICAL_LABEL",
    "TRANSPONDER_RIGHT_LABEL", "TRANSPONDER_LEFT_LABEL",
    "SEARCH_TYPE_TERRESTRIAL", "SEARCH_TYPE_CABLE", "DIGITAL_STR",
    "SATELLITE_SEARCH", "STANDBY_SEARCH_STR", "DYNAMIC_CHANNEL_UPDATE_STR",
    "OFF", "ON", "SATELLITE",
    "TKGS_START_UPDATE", "TKGS_OPERATING_MODE", "TKGS_UPDATE_FREQ",
    "TKGS_PREFERRED_LIST", "TKGS_RESET_LIST_VERSION",
    "TKGS_AUTOMOTIC", "TKGS_CUSTOMIZABLE", "TKGS_OFF",
    "PARENTAL_CONTROL", "SYSTEM_INFORMATION", "RECEPTION_INFORMATION",
    "CAS_MODULE", "UPGRADE", "NEW_PIN", "CONFIRM_PIN",
    "SATELLITE_LIST", "ANTENNA_INSTALLATION", "SATCODX",
    "SATELLITE_TUNER_CONFIGURATION", "WEST", "EAST",
    "ANTENNA_TYPE", "ANTENNA_TYPE_DIRECT", "ANTENNA_TYPE_UNICABLE",
    "ANTENNA_TYPE_DISEQC_SWITCH", "VERSION", "DISEQC_VERSION_1_0",
    "DISEQC_VERSION_1_1", "SINGLE", "DUAL",
    "ONE_RECORDING_AT_A_TIME", "TWO_RECORDINGS_ALLOWED",
    "UPLOAD_SATCODX", "DOWNLOAD_SATCODX",
    "DISEQC_SWITCH", "SATELLITE_POSITION_1", "SATELLITE_POSITION_2",
    "USER_BAND", "BAND_FREQ", "STANDARD", "NONE",
    "TRANSPONDER_LIST_TITLE", "TRANSPONDER_FREQUENCY_LABEL",
    "TRANSPONDER_POLARISATION_LABEL", "TRANSPONDER_SYMBOL_RATE_LABEL",
    "CLEAR_SERVICES_PROMPT", "SERVICE_LIST_CLEARED_PROMPT",
    "AUTO_SEARCH", "WAIT_SEVERAL_MIN", "SCANNING_TRANSPONDER",
    "NO_CHAN_AVAILABLE", "LOADING_MEDIA_BROWSER_NO_DRIVE",
    "DVR_PLEASE_WAIT", "EXPORT_SUCCESS",
    "POLARISATION_HORIZONTAL", "POLARISATION_VERTICAL",
    "TRANSPONDER_RIGHT_SHORT", "TRANSPONDER_LEFT_SHORT",
    "SATELLITE_NAME_LABEL", "SATELLITE_POSITION_LABEL",
    "SATELLITE_REFERENCE_TP_LABEL", "TRANSPONDER_NOT_DEFINED",
    "FIRST_INSTALL_START_PROMPT_NO_TUNER", "FTI_RESET_TV_MSG_NO_TUNER",
    "FIRST_INSTALL_START_PROMPT_DVR", "FIRST_INSTALL_START_PROMPT",
    "FTI_RESET_TV_MSG",
    "AI_ON_SOUND_DISABLE_CONFIRMATION_MSG",
    "NETWORK_TYPE", "IP_WIRED_DEVICE", "IP_WIRELESS_DEVICE", "WIFI_DIRECT",
    "DISABLED", "SCAN_WIRELESS_NETWORKS", "DISCONNECT", "WPS_EASY_SETUP",
    "INTERNET_SPEED_TEST", "MAIN_CLEAR_APPS_MEMORY", "WAKE_ON", NULL
};

int main(void)
{
    struct oa_langprofile *lp = NULL;
    if (oa_langprofile_open(&lp, "artifacts/profiles/mb230_langprofile.bin")) {
        puts("langprofile open failed");
        return 1;
    }
    struct oa_font_pack pack;
    memset(&pack, 0, sizeof pack);
    if (oa_font_pack_init(&pack,
            "artifacts/workbench/rootfs/vendor2/dynamic_ui/telefunken18_font_byte_data.txt",
            "artifacts/workbench/rootfs/vendor2/dynamic_ui/telefunken18_font_byte_data.bin")) {
        puts("font pack init failed");
        return 1;
    }
    unsigned char *buf = NULL;
    size_t size = 0;
    struct oa_bitmap_font font;
    if (oa_font_pack_read(&pack, 7, &buf, &size) ||
        oa_bitmap_font_open(&font, buf, size)) {
        puts("font7 open failed");
        return 1;
    }
    for (int i = 0; keys[i]; i++) {
        const char *dut = oa_langprofile_string(lp, keys[i], "dut");
        const char *eng = oa_langprofile_string(lp, keys[i], "eng");
        int adv_dut = -1, adv_eng = -1;
        oa_font_text_measure(&font, dut, 0, &adv_dut);
        oa_font_text_measure(&font, eng, 0, &adv_eng);
        printf("%-24s dut='%s' adv=%d | eng='%s' adv=%d\n", keys[i], dut,
               adv_dut, eng, adv_eng);
    }
    return 0;
}
