/* OmarchyTV boot screen script (upstream webos/app/boot.js @0x556a9d9):
 * CRT power-on, BIOS POST with OTV badge, flicker clear, systemd-style
 * start jobs, typed login prompt, block wordmark, fade to home.
 * Pure timing/text logic, shared by any skin; rendering stays in the
 * skin (colours come from the active theme). Sound cues and the QR
 * block of upstream are intentionally not modelled here. */
#ifndef OPENAURORA_BOOT_SCREEN_H
#define OPENAURORA_BOOT_SCREEN_H

#include <stddef.h>

#define OA_BOOT_COLUMNS 72
#define OA_BOOT_MAX_WAIT_MS 2500
#define OA_BOOT_SPIN_MS 420
#define OA_BOOT_CRT_MS 520
#define OA_BOOT_FLICKER_MS 140
#define OA_BOOT_HOLD_MS 900
#define OA_BOOT_FADE_MS 400
#define OA_BOOT_MAX_LINES 48
#define OA_BOOT_TEXT_MAX 64

enum {
    OA_BOOT_POST = 0,
    OA_BOOT_BLANK,
    OA_BOOT_MEMTEST,
    OA_BOOT_CLEAR,
    OA_BOOT_TITLE,
    OA_BOOT_OK,
    OA_BOOT_PROMPT,
    OA_BOOT_LOGO,
    OA_BOOT_INFO
};

/* Live probe (upstream live(key, timedOut)): returns 1 when answered
 * (*ok and text set), 0 while still unknown. With timed_out the probe
 * must answer. NULL probe answers ok with the scripted line text. */
typedef int (*oa_boot_probe_fn)(void *ud, const char *key, int timed_out,
                                int *ok, char *text, size_t cap);

typedef struct {
    int kind;
    /* 80: logo rows are 66 chars and bypass the 64-col fit (upstream
     * fits only post/info lines, never logo rows). */
    char text[80];
    char detail[OA_BOOT_TEXT_MAX + 1]; /* ok: job name; prompt: command */
    int at;
    int anim;
    char key[8];                       /* "", "net" or "pc" */
    int max_wait;
    int result;                        /* 0 unknown, 1 ok, -1 warn */
    char result_text[OA_BOOT_TEXT_MAX + 1];
} oa_boot_line;

typedef struct {
    oa_boot_line lines[OA_BOOT_MAX_LINES];
    int n;
    int bios_end;
    int logo_split; /* char column where the wordmark's 2nd word starts */
    int fade_at;
    int end_at;
    int held;
    int wait_start;
    oa_boot_probe_fn probe;
    void *probe_ud;
} oa_boot_script;

typedef struct {
    const char *version; /* NULL -> "dev" */
    const char *theme;   /* NULL -> "tokyo-night" */
    const char *model;   /* NULL -> "Smart TV" */
    int ram_mb;          /* <=0 omits the memtest line */
    const char *display; /* NULL/"" omits the line */
    int apps;            /* <0 omits the Indexed line */
    const char *user;    /* NULL -> "user" */
    const char *host;    /* NULL -> "omarchytv" */
    oa_boot_probe_fn probe;
    void *probe_ud;
} oa_boot_opts;

void oa_boot_build(oa_boot_script *s, const oa_boot_opts *o);
/* Script time for real_ms since start; holds while a live probe is
 * unanswered past its spinner (upstream clock()). */
int oa_boot_clock(oa_boot_script *s, int real_ms);
/* Visible lines at ms into out[] (a clear line wipes earlier ones,
 * itself excluded); returns the count stored. */
int oa_boot_visible(const oa_boot_script *s, int ms,
                    const oa_boot_line **out, int max);
float oa_boot_progress(const oa_boot_line *l, int ms);
int oa_boot_typed_chars(const oa_boot_line *l, int ms);
int oa_boot_spinning(const oa_boot_line *l, int ms);
int oa_boot_done_ok(const oa_boot_line *l);
const char *oa_boot_done_text(const oa_boot_line *l);
const char *oa_boot_spinner(int ms);
int oa_boot_flickering(const oa_boot_script *s, int ms);
float oa_boot_crt(int ms);
/* Memtest counter text into buf (the line text once settled). */
void oa_boot_mem_text(const oa_boot_line *l, int ms, char *buf, size_t cap);
/* 5-row block rendering of text; '#' cells are filled blocks. */
void oa_boot_block_rows(const char *text, char rows[5][80]);
int oa_boot_split_column(const char *text);
/* mode: 0 boot, 1 wake, 2 off. reason: 0 start, 1 wake. */
int oa_boot_should_play(int mode, int reason);

#endif
