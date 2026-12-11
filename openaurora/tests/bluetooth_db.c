/* Paired-device XML DB: vendor-format round trip, tag parsing of a
 * hand-written vendor file, mode predicate. Pure host/file test. */
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "openaurora/bluetooth_db.h"

static char slurp[8192];

static const char *read_file(const char *path)
{
    FILE *f = fopen(path, "r");
    size_t n;
    assert(f);
    n = fread(slurp, 1, sizeof slurp - 1, f);
    slurp[n] = '\0';
    fclose(f);
    return slurp;
}

int main(void)
{
    char path[128];
    oa_bt_db_entry in[2], out[OA_BT_DB_MAX];
    const char *xml;
    int n;

    snprintf(path, sizeof path, "/tmp/opencode/btdb-test-%ld.xml",
             (long)getpid());

    /* Missing file loads as zero entries. */
    assert(oa_bt_db_load(path, out, OA_BT_DB_MAX) == 0);

    memset(in, 0, sizeof in);
    in[0].addr[0] = 0xaa; in[0].addr[1] = 0xbb;
    strcpy(in[0].name, "Living & Room <SPK>");
    in[0].cod[0] = 0x24; in[0].cod[1] = 0x08; in[0].cod[2] = 0x04;
    in[1].addr[5] = 0x11;
    strcpy(in[1].name, "TV Remote");
    in[1].cod[1] = 0x8c & 0x1f; in[1].cod[2] = 0x8c;

    assert(oa_bt_db_save(path, in, 2) == 0);
    xml = read_file(path);
    /* Vendor declaration/root and element order/formats. */
    assert(strstr(xml, "<?xml version=\"1.0\" encoding=\"UTF-8\" "
                        "standalone=\"yes\"?>") == xml);
    assert(strstr(xml, "<bt_devices>") != NULL);
    assert(strstr(xml, "<device value=\"0\">") != NULL);
    assert(strstr(xml, "<bd_addr>AA:BB:00:00:00:00</bd_addr>") != NULL);
    assert(strstr(xml, "<device_name>Living &amp; Room "
                        "&lt;SPK&gt;</device_name>") != NULL);
    assert(strstr(xml, "<class_of_device>24:08:04</class_of_device>") != NULL);
    assert(strstr(xml, "<available_services>0x00000000"
                        "</available_services>") != NULL);
    assert(strstr(xml, "<link_key>00:00:00:00:00:00:00:00:00:00:00:00:00"
                        "</link_key>") != NULL);
    assert(strstr(xml, "<lmp_version>0</lmp_version>") != NULL);
    /* Order: bd_addr < device_name < class_of_device. */
    assert(strstr(xml, "<bd_addr>") < strstr(xml, "<device_name>") &&
           strstr(xml, "<device_name>") <
               strstr(xml, "<class_of_device>"));

    n = oa_bt_db_load(path, out, OA_BT_DB_MAX);
    assert(n == 2);
    assert(!memcmp(out[0].addr, in[0].addr, 6));
    assert(!strcmp(out[0].name, "Living & Room <SPK>"));
    assert(!memcmp(out[0].cod, in[0].cod, 3));
    assert(!strcmp(out[1].name, "TV Remote") && out[1].addr[5] == 0x11);

    /* Hand-written vendor file (all fields present) parses, and
     * malformed device blocks are skipped. */
    {
        FILE *f = fopen(path, "w");
        assert(f);
        fputs("<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
              "<bt_devices>\n<device value=\"0\">\n"
              "<bd_addr>01:23:45:67:89:AB</bd_addr>\n"
              "<device_name>Vendor Box</device_name>\n"
              "<class_of_device>24:58:00</class_of_device>\n"
              "<available_services>0x00180400</available_services>\n"
              "<trusted_services>0x00000000</trusted_services>\n"
              "<is_default_hs>0</is_default_hs><stored>1</stored>\n"
              "<link_key_present>1</link_key_present>\n"
              "<link_key>AA:BB:CC:DD:EE:FF:00:11:22:33:44:55:66</link_key>\n"
              "<key_type>0</key_type><io_cap>3</io_cap>\n"
              "<pid>0x1234</pid><vid>0x5678</vid><version>0x0001</version>\n"
              "<features>00:00:00:00:00:00:00:00</features>\n"
              "<lmp_version>6</lmp_version>\n</device>\n"
              "<device value=\"1\"><bd_addr>ZZ</bd_addr></device>\n"
              "</bt_devices>\n", f);
        fclose(f);
    }
    n = oa_bt_db_load(path, out, OA_BT_DB_MAX);
    assert(n == 1);
    assert(out[0].addr[0] == 0x01 && out[0].addr[5] == 0xab);
    assert(!strcmp(out[0].name, "Vendor Box"));
    assert(out[0].cod[0] == 0x24 && out[0].cod[1] == 0x58);

    /* Vendor mode predicate (getPairedDevicesDB @0x9d2b2c). */
    {
        const uint8_t audio_cod[3] = { 0x24, 0x08, 0x04 };
        const uint8_t remote_cod[3] = { 0x00, 0x0c, 0x8c };
        const uint8_t zero_cod[3] = { 0, 0, 0 };
        /* audio cod: (0x04&0xfc)!=0 and (0x08&0x1f)!=0 -> not mode 0
         * by the vendor predicate (dialog audio list relies on the
         * minor-class bits of real audio CODs). */
        assert(oa_bt_db_matches_mode(audio_cod, 0) == 0);
        assert(oa_bt_db_matches_mode(remote_cod, 0x8c) == 1);
        assert(oa_bt_db_matches_mode(audio_cod, 0xfc) == 1);
        assert(oa_bt_db_matches_mode(zero_cod, 0) == 1);
        assert(oa_bt_db_matches_mode(remote_cod, 0) == 0);
    }

    unlink(path);
    puts("ok bluetooth db: vendor format round trip, parse, mode predicate");
    return 0;
}
