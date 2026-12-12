#ifndef BEAMPSP_UTIL_LOG_H
#define BEAMPSP_UTIL_LOG_H

/* Append-only text log on the memory stick, readable from a PC afterwards. */
#define LOG_PATH "ms0:/PSP/GAME/BeamPSP/log.txt"

void log_reset(void);
void log_printf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

#endif
