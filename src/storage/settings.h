#ifndef BEAMPSP_STORAGE_SETTINGS_H
#define BEAMPSP_STORAGE_SETTINGS_H

/*
 * Persistent settings, kept as "key = value" lines in settings.txt next to
 * the EBOOT. Unknown keys and bad values are ignored (defaults stay), so
 * old or hand-edited files always load.
 */

#define SETTINGS_FILE_NAME "settings.txt"

#define SETTINGS_MAX_EXTRA_REPEATS 5

typedef struct {
    char last_remote[64];  /* file name of the last opened remote, "" = none */
    int open_last;         /* open last_remote directly on start */
    int pulse;             /* IR pulse preset index (irda_pulse_*), -1 = driver default */
    int extra_repeats;     /* repeat frames added to every press, 0..5 */
    int carrier_hz;        /* carrier override, 0 = from the remote file */
    int learn_mode;        /* IrRxMode */
    int learn_baud;        /* index into the irrx baud list */
} Settings;

/* Carrier override choices (0 = auto). */
#define SETTINGS_CARRIER_COUNT 6
extern const int k_settings_carriers[SETTINGS_CARRIER_COUNT];

void settings_defaults(Settings *s);

/* Load from path over the defaults. Returns 0, or -1 if the file is missing. */
int settings_load(const char *path, Settings *s);

/* Write the file. Returns 0 or -1. */
int settings_save(const char *path, const Settings *s);

#endif
