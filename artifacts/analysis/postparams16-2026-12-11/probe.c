/* Offline probe: query EFSL profile keys used by SetPostParamsValue(16). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "openaurora/efsl_profile.h"

static int query(const char *path, const char *const *section_path,
                 const char *key)
{
    FILE *f = fopen(path, "rb");
    if (!f) { printf("%s: open failed\n", path); return -1; }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *buf = malloc((size_t)n);
    if (!buf || fread(buf, 1, (size_t)n, f) != (size_t)n) {
        printf("%s: read failed\n", path); fclose(f); free(buf); return -1;
    }
    fclose(f);
    oa_efsl_profile p = { buf, (size_t)n };
    if (oa_efsl_open(&p, buf, (size_t)n) != 0) {
        printf("%s: efsl_open failed\n", path); free(buf); return -1;
    }
    oa_efsl_section sec;
    if (oa_efsl_root(&p, &sec) != 0) {
        printf("%s: root failed\n", path); free(buf); return -1;
    }
    for (int i = 0; section_path && section_path[i]; i++) {
        int rc2 = oa_efsl_open_section(&p, &sec, section_path[i], &sec);
        printf("%s: open %s rc=%d count=%u\n", path, section_path[i], rc2,
               sec.count);
        if (rc2 != 0) {
            free(buf); return -1;
        }
    }
    /* debug: dump raw entries of the final section */
    for (uint32_t i = 0; i < sec.count && i < 8; i++) {
        const uint8_t *e = buf + sec.entries + (size_t)i * 0x14;
        uint32_t h, ty, ln;
        memcpy(&h, e, 4); memcpy(&ty, e + 4, 4); memcpy(&ln, e + 8, 4);
        printf("  entry%u hash=0x%08x type=%u len/a=%u off=%u raw:",
               i, h, ty, ln,
               (unsigned)(e[12] | (e[13] << 8) | (e[14] << 16) |
                          ((uint32_t)e[15] << 24)));
        for (int b = 0; b < 20; b++)
            printf(" %02x", e[b]);
        printf("\n");
    }
    const char *cands[] = { "DTSVirtualX", "Enable", "Enabled", "Value",
                            "DTSVX", "VirtualX", "Mode", "On", "DTS" };
    for (int i = 0; cands[i]; i++)
        printf("  hash(%s)=0x%08x\n", cands[i], oa_efsl_hash(cands[i]));
    uint8_t out[256];
    size_t out_len = 0;
    int rc = oa_efsl_read_value(&p, &sec, key, out, sizeof out, &out_len);
    if (rc != 0) {
        printf("%s key %s: read rc=%d\n", path, key, rc);
        free(buf); return -1;
    }
    printf("%s key %s: len=%zu bytes:", path, key, out_len);
    for (size_t i = 0; i < out_len && i < 32; i++)
        printf(" %02x", out[i]);
    if (out_len >= 4) {
        uint32_t v;
        memcpy(&v, out, 4);
        printf("  as_u32=%u as_i32=%d", v, (int)v);
    }
    printf("  as_str='%.*s'\n", (int)(out_len < 64 ? out_len : 64), out);
    free(buf);
    return 0;
}

int main(void)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    const char *hw = "artifacts/profiles/mb230_hwprofile.bin";
    const char *sw = "artifacts/profiles/mb230_swprofile.bin";
    const char *st[] = { "AudioSettings", "SurroundType", NULL };
    const char *vx[] = { "Config", "Sound", "DTSVirtualX", NULL };
    query(hw, st, "SurroundTypeSelection");
    query(sw, vx, "DTSVirtualX");
    query("artifacts/profiles/mb230_devprofile.bin", NULL, "NTSMode");
    return 0;
}
