/* Offline probe: hwprofile equalizer preset band values. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "openaurora/efsl_profile.h"

static const char *modes[] = { "Music", "Movie", "Speech", "Flat",
                               "Classic", "User", NULL };
static const char *bands[] = { "120Hz", "500Hz", "1.5KHz", "5.0KHz",
                               "10.0KHz", NULL };

int main(void)
{
    FILE *f = fopen("artifacts/profiles/mb230_hwprofile.bin", "rb");
    if (!f) { puts("open failed"); return 1; }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *buf = malloc((size_t)n);
    if (!buf || fread(buf, 1, (size_t)n, f) != (size_t)n) return 1;
    fclose(f);
    oa_efsl_profile p = { buf, (size_t)n };
    if (oa_efsl_open(&p, buf, (size_t)n) != 0) { puts("open efsl failed"); return 1; }
    oa_efsl_section audio, eq;
    if (oa_efsl_root(&p, &audio) != 0 ||
        oa_efsl_open_section(&p, &audio, "AudioSettings", &audio) != 0 ||
        oa_efsl_open_section(&p, &audio, "EqualizerSettings", &eq) != 0) {
        puts("section walk failed");
        return 1;
    }
    printf("EqualizerSettings count=%u\n", eq.count);
    for (int m = 0; modes[m]; m++) {
        oa_efsl_section sec;
        if (oa_efsl_open_section(&p, &eq, modes[m], &sec) != 0) {
            printf("%s: section missing\n", modes[m]);
            continue;
        }
        printf("%s (count=%u):", modes[m], sec.count);
        for (int b = 0; bands[b]; b++) {
            uint32_t want = oa_efsl_hash(bands[b]);
            int found = 0;
            for (uint32_t i = 0; i < sec.count && !found; i++) {
                const uint8_t *e = buf + sec.entries + (size_t)i * 0x14;
                uint32_t h, ty;
                int32_t v;
                memcpy(&h, e, 4);
                memcpy(&ty, e + 4, 4);
                if (h == want && (ty & 0xff) == 5) {
                    memcpy(&v, e + 12, 4);
                    printf(" %s=%d", bands[b], (int)v);
                    found = 1;
                }
            }
            if (!found)
                printf(" %s=MISS", bands[b]);
        }
        printf("\n");
    }
    /* Also dump raw entries of the Music section for type inspection. */
    oa_efsl_section sec;
    if (oa_efsl_open_section(&p, &eq, "Music", &sec) == 0) {
        for (uint32_t i = 0; i < sec.count && i < 8; i++) {
            const uint8_t *e = buf + sec.entries + (size_t)i * 0x14;
            uint32_t h, ty;
            memcpy(&h, e, 4);
            memcpy(&ty, e + 4, 4);
            printf("Music entry%u hash=0x%08x type=%u raw:", i, h, ty);
            for (int b = 0; b < 20; b++)
                printf(" %02x", e[b]);
            printf("\n");
        }
    }
    return 0;
}
