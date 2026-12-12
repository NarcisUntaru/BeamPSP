#include "settings.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const int k_settings_carriers[SETTINGS_CARRIER_COUNT] = { 0, 36000, 38000, 40000, 56000, 33000 };

void settings_defaults(Settings *s)
{
    memset(s, 0, sizeof(*s));
    s->pulse = -1;
}

static char *trim(char *p)
{
    while (isspace((unsigned char)*p))
        p++;
    char *end = p + strlen(p);
    while (end > p && isspace((unsigned char)end[-1]))
        *--end = '\0';
    return p;
}

/* Integer in [lo, hi], else keep *out. */
static void read_int(const char *value, int lo, int hi, int *out)
{
    char *end;
    long v = strtol(value, &end, 10);
    if (end != value && *end == '\0' && v >= lo && v <= hi)
        *out = (int)v;
}

int settings_load(const char *path, Settings *s)
{
    settings_defaults(s);
    FILE *f = fopen(path, "r");
    if (f == NULL)
        return -1;

    char line[160];
    while (fgets(line, sizeof(line), f)) {
        char *p = trim(line);
        if (*p == '#' || *p == '\0')
            continue;
        char *eq = strchr(p, '=');
        if (eq == NULL)
            continue;
        *eq = '\0';
        char *key = trim(p), *value = trim(eq + 1);

        if (strcmp(key, "last_remote") == 0) {
            /* A bare file name only: no paths. */
            if (strlen(value) < sizeof(s->last_remote) && strchr(value, '/') == NULL)
                snprintf(s->last_remote, sizeof(s->last_remote), "%s", value);
        } else if (strcmp(key, "open_last") == 0) {
            read_int(value, 0, 1, &s->open_last);
        } else if (strcmp(key, "pulse") == 0) {
            read_int(value, -1, 31, &s->pulse);
        } else if (strcmp(key, "extra_repeats") == 0) {
            read_int(value, 0, SETTINGS_MAX_EXTRA_REPEATS, &s->extra_repeats);
        } else if (strcmp(key, "carrier_hz") == 0) {
            int hz = -1;
            read_int(value, 0, 100000, &hz);
            for (int i = 0; i < SETTINGS_CARRIER_COUNT; i++)
                if (hz == k_settings_carriers[i])
                    s->carrier_hz = hz;
        } else if (strcmp(key, "learn_mode") == 0) {
            read_int(value, 0, 15, &s->learn_mode);
        } else if (strcmp(key, "learn_baud") == 0) {
            read_int(value, 0, 31, &s->learn_baud);
        }
    }
    fclose(f);
    return 0;
}

int settings_save(const char *path, const Settings *s)
{
    FILE *f = fopen(path, "w");
    if (f == NULL)
        return -1;
    fprintf(f, "# BeamPSP settings (written by the app)\n");
    fprintf(f, "last_remote = %s\n", s->last_remote);
    fprintf(f, "open_last = %d\n", s->open_last);
    fprintf(f, "pulse = %d\n", s->pulse);
    fprintf(f, "extra_repeats = %d\n", s->extra_repeats);
    fprintf(f, "carrier_hz = %d\n", s->carrier_hz);
    fprintf(f, "learn_mode = %d\n", s->learn_mode);
    fprintf(f, "learn_baud = %d\n", s->learn_baud);
    return fclose(f) == 0 ? 0 : -1;
}
