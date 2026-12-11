/* Antenna tune-apply plans (doTune @0xd9abf8/@0xda0034/@0xd9c9b4). */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "openaurora/antenna_tune.h"

int main(void)
{
    oa_ant_tune_plan p;

    /* Direct: no validity gate, switch 0, configure 0. */
    oa_ant_tune_plan_build(0, 0, 0, &p);
    assert(p.valid == 1 && p.clear_settings == 0 && p.switch_type == 0 &&
           p.configure_type == 0 && p.do_tune == 1 && p.unicable_call == 0);
    /* Fransat profile blocks the tune step only. */
    oa_ant_tune_plan_build(0, 0, 1, &p);
    assert(p.do_tune == 0 && p.configure_type == 0);

    /* Diseqc: invalid -> clear; valid -> switch 3, configure 2. */
    oa_ant_tune_plan_build(2, 0, 0, &p);
    assert(p.valid == 0 && p.clear_settings == 1 && p.do_tune == 0);
    oa_ant_tune_plan_build(2, 1, 0, &p);
    assert(p.valid == 1 && p.switch_type == 3 && p.configure_type == 2 &&
           p.do_tune == 1);

    /* Unicable: invalid -> clear; valid -> vt+0x44, configure 1. */
    oa_ant_tune_plan_build(1, 0, 0, &p);
    assert(p.clear_settings == 1 && p.configure_type == 1);
    oa_ant_tune_plan_build(1, 1, 0, &p);
    assert(p.unicable_call == 1 && p.configure_type == 1 &&
           p.do_tune == 1);
    oa_ant_tune_plan_build(1, 1, 1, &p);
    assert(p.do_tune == 0 && p.unicable_call == 1);

    /* Unknown type falls into the Direct shape (configure=type). */
    oa_ant_tune_plan_build(9, 1, 0, &p);
    assert(p.configure_type == 9 && p.switch_type == 0);

    /* Timer outcome: ret 0 -> retune, nonzero -> signal poll. */
    assert(oa_ant_tune_next_timer(0, 0) == OA_ANT_TIMER_NONE);
    assert(oa_ant_tune_next_timer(0, 1) == OA_ANT_TIMER_NONE);
    assert(oa_ant_tune_next_timer(1, 0) == OA_ANT_TIMER_TUNE);
    assert(oa_ant_tune_next_timer(1, 1) == OA_ANT_TIMER_SIGNAL);
    assert(oa_ant_tune_next_timer(1, -5) == OA_ANT_TIMER_SIGNAL);

    oa_ant_tune_plan_build(0, 1, 0, NULL); /* NULL out tolerated */

    puts("ok antenna tune: per-type plans, fransat gate, timer outcomes");
    return 0;
}
