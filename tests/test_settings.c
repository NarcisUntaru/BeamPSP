/* Host unit tests for the settings file. */
#include <stdio.h>
#include <string.h>

#include "storage/settings.h"

static int g_failed = 0;
static int g_checks = 0;

#define CHECK(cond) do { \
    g_checks++; \
    if (!(cond)) { g_failed++; printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } \
} while (0)

static void write_file(const char *path, const char *text)
{
    FILE *f = fopen(path, "w");
    fputs(text, f);
    fclose(f);
}

static void test_defaults_and_missing(const char *path)
{
    printf("defaults / missing file\n");
    Settings s;
    remove(path);
    CHECK(settings_load(path, &s) == -1);
    CHECK(s.last_remote[0] == '\0');
    CHECK(s.pulse == -1);
    CHECK(s.open_last == 0 && s.extra_repeats == 0 && s.carrier_hz == 0);
}

static void test_round_trip(const char *path)
{
    printf("round trip\n");
    Settings a, b;
    settings_defaults(&a);
    snprintf(a.last_remote, sizeof(a.last_remote), "samsung_tv.txt");
    a.open_last = 1;
    a.pulse = 3;
    a.extra_repeats = 2;
    a.carrier_hz = 38000;
    a.learn_mode = 1;
    a.learn_baud = 4;
    CHECK(settings_save(path, &a) == 0);
    CHECK(settings_load(path, &b) == 0);
    CHECK(memcmp(&a, &b, sizeof(a)) == 0);
}

static void test_bad_values(const char *path)
{
    printf("bad values keep the defaults\n");
    write_file(path,
               "# comment\n"
               "\n"
               "  last_remote =  lg_tv.txt  \n"
               "open_last = 7\n"
               "pulse = abc\n"
               "extra_repeats = 99\n"
               "carrier_hz = 12345\n"
               "learn_mode = -3\n"
               "no equals sign here\n"
               "unknown_key = 1\n");
    Settings s;
    CHECK(settings_load(path, &s) == 0);
    CHECK(strcmp(s.last_remote, "lg_tv.txt") == 0);
    CHECK(s.open_last == 0);
    CHECK(s.pulse == -1);
    CHECK(s.extra_repeats == 0);
    CHECK(s.carrier_hz == 0);
    CHECK(s.learn_mode == 0);

    write_file(path, "last_remote = ../../etc/x.txt\nextra_repeats=5\ncarrier_hz=56000\n");
    CHECK(settings_load(path, &s) == 0);
    CHECK(s.last_remote[0] == '\0');
    CHECK(s.extra_repeats == 5);
    CHECK(s.carrier_hz == 56000);
}

int main(int argc, char **argv)
{
    const char *path = argc > 1 ? argv[1] : "settings_test.txt";
    test_defaults_and_missing(path);
    test_round_trip(path);
    test_bad_values(path);
    remove(path);
    printf("%d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
