#ifndef BEAMPSP_IR_TIMING_H
#define BEAMPSP_IR_TIMING_H

/*
 * Common representation of an IR signal: alternating mark/space durations
 * in microseconds, always starting with a mark. Encoders produce it, the
 * modulator turns it into IrDA bytes, the learn mode will do the reverse.
 */
#define IR_MAX_DURATIONS 256

typedef struct {
    int count;
    int us[IR_MAX_DURATIONS];
} IrTiming;

static inline void ir_timing_clear(IrTiming *t)
{
    t->count = 0;
}

/* Append a duration; merges with the previous one if it has the same kind. */
static inline void ir_timing_add(IrTiming *t, int is_mark, int us)
{
    int want_mark_slot = (t->count % 2) == 0;
    if (t->count > 0 && want_mark_slot != is_mark) {
        t->us[t->count - 1] += us;
        return;
    }
    if (t->count == 0 && !is_mark)
        return; /* a signal never starts with a space */
    if (t->count < IR_MAX_DURATIONS)
        t->us[t->count++] = us;
}

#endif
