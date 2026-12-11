/* InstallationType enum values.
 * Recovered from call sites and switch sites (aurora MD5
 * 64c252340d3af6c5d66072611b7bad7a):
 *  - doNavigateAntennaInstallationDialog passes 5 to all
 *    AntennaSettings*Dialog ctors (stored at dialog+0x22c0/
 *    +0x22d8; used verbatim as the Unicable/DiSEqC mask index).
 *  - doNavigateAutoSearchDialog @0xd250b0 forwards by SearchType:
 *    case 0 -> type 2, case 5 -> type 14 (0xe), case 3 -> type 16
 *    (0x10), case 6 -> type 18 (0x12), all into
 *    DemoApp::doSatelliteAutoSearchDlg.
 *  - InstallationType 1 with SearchType 7 -> FastScan antenna
 *    installation; 10/11 -> doFransatInstallation; 12 ->
 *    doFransatOPInstallation.
 *  - Direct saveSettings: type 2 early-returns; type 0xc (12)
 *    shows the FastScan satellite prompt (Astra 3A / Eutelsat 9A
 *    or Astra 1A by isThereAnyFastScanSatellites); types 0xf/0x10
 *    take the key-push 0x211 path (0xf mutates to 1 first).
 *  - Diseqc saveSettings: type 2 early-returns; 0x13/0x15 check
 *    isPolsatSatelliteSelected (Hotbird prompt family).
 * Names below mark evidenced roles; exact upstream enum spellings
 * were not recovered. */
#ifndef OPENAURORA_INSTALLATION_TYPE_H
#define OPENAURORA_INSTALLATION_TYPE_H

#define OA_INST_TYPE_GENERIC 2
#define OA_INST_TYPE_ANTENNA_INSTALL 5
#define OA_INST_TYPE_FASTSCAN 12
#define OA_INST_TYPE_FRANSAT 10
#define OA_INST_TYPE_FRANSAT_ALT 11
#define OA_INST_TYPE_CABLE 16
#define OA_INST_TYPE_CABLE_NETWORK 18
#define OA_INST_TYPE_POLSAT_A 19
#define OA_INST_TYPE_POLSAT_B 21

/* Role name for a value ("" when unknown). */
const char *oa_inst_type_name(int installation_type);

/* SearchType that forwards this InstallationType at the recovered
 * doSatelliteAutoSearchDlg call sites; -1 when none. */
int oa_inst_type_search_type(int installation_type);

/* InstallationType forwarded for a SearchType (0/3/5/6 arms);
 * -1 when the arm does not forward to doSatelliteAutoSearchDlg. */
int oa_inst_type_for_search_type(int search_type);

#endif /* OPENAURORA_INSTALLATION_TYPE_H */
