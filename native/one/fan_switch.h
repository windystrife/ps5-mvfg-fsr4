/* fan_switch.h - F5f: the custom fan threshold (the menu's Fan row). The console's fan controller spins up once the
 * APU reaches a threshold temperature; /dev/icc_fan's ioctl FAN_IOCTL sets that threshold (the technique OnionHEN Mod's
 * daemon uses, daemon_fan.cpp; its clamp is 0..100 C and its "automatic" value 77 C). The firmware puts its own curve
 * back shortly after a write, so a privileged process writes the threshold again every FAN_REWRITE_S seconds while one
 * is picked, and writes FAN_AUTO_C once when the pick goes back to AUTO.
 *
 * The switches: /data/ps5-fg-fan-<C> for each threshold the row offers (one at a time, as Field of view's); none = AUTO.
 * Several there by hand: the LOWEST threshold wins (the cooler, louder side). A lower threshold = the fan spins up
 * earlier: cooler and louder.
 *
 * Shared, with no process access, C and C++: the module's menu (menu.inc: the row <-> its switches), the payload and
 * the auto-launcher (sensors.inc: the rewrite loop, which reads the same switches - it cannot see the module's memory)
 * and the host test (m3b3/tests/menu_test.cpp). The module itself never opens /dev/icc_fan (the game's sandbox). */
#pragma once
#include <stddef.h>
#include <stdio.h>

#define FAN_AUTO_C 77     /* the firmware's own threshold: what turning the custom fan off writes (OnionHEN: 77) */
#define FAN_CLAMP_MIN_C 0 /* OnionHEN's clamp_fan_threshold */
#define FAN_CLAMP_MAX_C 100
#define FAN_REWRITE_S 2.0 /* the firmware reasserts its curve: write again this often */
#define FAN_IOCTL 0xC01C8F07u
#define FAN_DEV "/dev/icc_fan"
#define FAN_BUF 32 /* the request encodes 28 bytes (IOCPARM_LEN of 0xC01C8F07): room for a copy-out. Byte 5: the threshold */
#define FAN_NVALS 6 /* AUTO + the thresholds below */

/* the row's values: index 0 = AUTO, then the thresholds in C, the loudest last. None above 77: hotter than the
 * firmware's own is not offered */
__attribute__((unused)) static const int k_fan_c[FAN_NVALS] = {-1, 70, 65, 60, 55, 50};
__attribute__((unused)) static const char *const k_fan_names[FAN_NVALS] = {"AUTO", "70°C", "65°C", "60°C", "55°C",
                                                                           "50°C"};

static inline int fan_clamp(int c)
{
    return c < FAN_CLAMP_MIN_C ? FAN_CLAMP_MIN_C : c > FAN_CLAMP_MAX_C ? FAN_CLAMP_MAX_C : c;
}
/* the threshold a row value stands for, clamped; -1: AUTO (or a value out of range) */
static inline int fan_celsius(int idx)
{
    return idx > 0 && idx < FAN_NVALS ? fan_clamp(k_fan_c[idx]) : -1;
}
/* the switch of row value idx (1..FAN_NVALS-1), past "/data/ps5-fg-": "fan-60"; "" for AUTO */
static inline const char *fan_switch(char *b, size_t n, int idx)
{
    if (idx > 0 && idx < FAN_NVALS)
        snprintf(b, n, "fan-%d", k_fan_c[idx]);
    else if (n)
        b[0] = 0;
    return b;
}
/* the row value from the switches: on(name, ctx) says whether /data/ps5-fg-<name> is there. The lowest threshold
 * present wins (the loudest value is the last index) */
static inline int fan_from_switches(int (*on)(const char *name, void *ctx), void *ctx)
{
    char b[16];
    for (int idx = FAN_NVALS - 1; idx > 0; idx--)
        if (on(fan_switch(b, sizeof(b), idx), ctx))
            return idx;
    return 0;
}

/* the rewrite loop's state (one per privileged process). Called about once a second; acts every FAN_REWRITE_S. */
struct fan_hold
{
    int held;       /* the threshold being held (C); -1: none (the firmware's own curve) */
    int fail_said;  /* a failed write was logged: not again until a write works */
    double next_t;  /* when to act next (seconds, monotonic); 0: at once */
};
enum
{
    FAN_EV_NONE,    /* nothing to say (a rewrite of the same threshold, or nothing to do) */
    FAN_EV_START,   /* a threshold picked: the first write */
    FAN_EV_CHANGE,  /* another threshold */
    FAN_EV_RESTORE  /* back to AUTO: FAN_AUTO_C written once */
};
static inline void fan_hold_init(struct fan_hold *h)
{
    h->held = -1, h->fail_said = 0, h->next_t = 0.0;
}
/* what to do now: returns 1 with *write_c set when the threshold is to be written (and *event what to log), 0 when
 * nothing is to be written. want_c: fan_celsius() of the switches, read at this step (-1 AUTO) */
static inline int fan_plan(struct fan_hold *h, int want_c, double now, int *write_c, int *event)
{
    *event = FAN_EV_NONE;
    *write_c = -1;
    if (now < h->next_t)
        return 0;
    h->next_t = now + FAN_REWRITE_S;
    if (want_c >= 0)
    {
        *event = h->held < 0 ? FAN_EV_START : h->held != want_c ? FAN_EV_CHANGE : FAN_EV_NONE;
        if (*event != FAN_EV_NONE)
            h->fail_said = 0;
        h->held = want_c;
        *write_c = fan_clamp(want_c);
        return 1;
    }
    if (h->held >= 0)
    {
        h->held = -1;
        h->fail_said = 0;
        *event = FAN_EV_RESTORE;
        *write_c = FAN_AUTO_C;
        return 1;
    }
    return 0;
}
/* after a write: 1 = a failure to log now (the first since the last write that worked, or since a new pick) */
static inline int fan_result(struct fan_hold *h, int ok)
{
    if (ok)
    {
        h->fail_said = 0;
        return 0;
    }
    if (h->fail_said)
        return 0;
    h->fail_said = 1;
    return 1;
}
