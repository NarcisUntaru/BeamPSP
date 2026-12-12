/* Host unit tests for saving learned buttons. */
#include <stdio.h>
#include <string.h>

#include "ir/encode.h"
#include "ir/encoders/samsung.h"
#include "storage/learned.h"
#include "storage/remote.h"

static int g_failed = 0;
static int g_checks = 0;

#define CHECK(cond) do { \
    g_checks++; \
    if (!(cond)) { g_failed++; printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } \
} while (0)

static Remote g_r;

static void test_format(void)
{
    printf("format\n");
    char buf[REMOTE_LINE_MAX];
    IrDecoded d = { PROTO_SAMSUNG32, 0x07, 0x02, 0 };
    CHECK(learned_format_value(buf, sizeof(buf), &d, NULL, 0) > 0);
    CHECK(strcmp(buf, "samsung32 0x07 0x02") == 0);

    IrDecoded none = { PROTO_NONE, 0, 0, 0 };
    IrTiming t = { 3, { 900, 450, 560 } };
    CHECK(learned_format_value(buf, sizeof(buf), &none, &t, 0) > 0);
    CHECK(strcmp(buf, "raw 38000 900 450 560") == 0);
    CHECK(learned_format_value(buf, sizeof(buf), &none, &t, 36700) > 0);
    CHECK(strcmp(buf, "raw 36700 900 450 560") == 0);

    IrTiming empty = { 0, { 0 } };
    CHECK(learned_format_value(buf, sizeof(buf), &none, &empty, 0) == -1);
    CHECK(learned_format_value(buf, 8, &none, &t, 0) == -1);
}

static void test_append(const char *path)
{
    printf("append (%s)\n", path);
    remove(path);
    char name[32];
    IrDecoded d = { PROTO_SAMSUNG32, 0x07, 0x02, 0 };
    IrDecoded none = { PROTO_NONE, 0, 0, 0 };
    static IrTiming t;
    samsung_encode(&t, 0x07, 0x99); /* any long raw signal */

    CHECK(learned_append(path, &d, NULL, 0, NULL, name, sizeof(name)) == 0);
    CHECK(strcmp(name, "Learned 01") == 0);
    CHECK(learned_append(path, &none, &t, 0, NULL, name, sizeof(name)) == 0);
    CHECK(strcmp(name, "Learned 02") == 0);
    CHECK(learned_append(path, &none, NULL, 0, NULL, name, sizeof(name)) == -3);

    CHECK(remote_load_file(&g_r, path) == 0);
    CHECK(strcmp(g_r.name, "Learned") == 0);
    CHECK(g_r.button_count == 2);
    CHECK(g_r.buttons[0].protocol == PROTO_SAMSUNG32);
    CHECK(g_r.buttons[0].address == 0x07 && g_r.buttons[0].command == 0x02);
    CHECK(g_r.buttons[1].protocol == PROTO_RAW);
    CHECK(g_r.buttons[1].raw_count == t.count);
    CHECK(g_r.buttons[1].carrier_hz == LEARNED_RAW_CARRIER);
    CHECK(memcmp(&g_r.raw_pool[g_r.buttons[1].raw_offset], t.us, sizeof(int) * (size_t)t.count) == 0);

    /* The saved raw button encodes back to the same timing. */
    static IrFrames fr;
    CHECK(ir_encode_button(&g_r, &g_r.buttons[1], 0, &fr) == 1);
    CHECK(fr.first.count == t.count);

    /* A file edited by hand without a final newline, and a renamed clash. */
    FILE *f = fopen(path, "ab");
    fputs("Learned 04 = nec 0x04 0x08", f);
    fclose(f);
    CHECK(learned_append(path, &d, NULL, 0, NULL, name, sizeof(name)) == 0);
    CHECK(strcmp(name, "Learned 05") == 0); /* 3 buttons -> "04" taken -> "05" */
    CHECK(remote_load_file(&g_r, path) == 0);
    CHECK(g_r.button_count == 4);
    CHECK(strcmp(g_r.buttons[2].name, "Learned 04") == 0);
    CHECK(strcmp(g_r.buttons[3].name, "Learned 05") == 0);

    /* Full remote. */
    remove(path);
    int ret = 0;
    for (int i = 0; i < REMOTE_MAX_BUTTONS && ret == 0; i++)
        ret = learned_append(path, &d, NULL, 0, NULL, name, sizeof(name));
    CHECK(ret == 0);
    CHECK(learned_append(path, &d, NULL, 0, NULL, name, sizeof(name)) == -2);
    CHECK(remote_load_file(&g_r, path) == 0 && g_r.button_count == REMOTE_MAX_BUTTONS);
    remove(path);

    CHECK(learned_append("/nonexistent-dir/x/learned.txt", &d, NULL, 0, NULL, name, sizeof(name)) == -1);
}

static void test_clean_name(void)
{
    printf("clean name\n");
    char out[REMOTE_NAME_MAX];
    CHECK(learned_clean_name("  Vol +  ", out, sizeof(out)) == 5 && strcmp(out, "Vol +") == 0);
    CHECK(learned_clean_name("a=b#c [d]", out, sizeof(out)) > 0 && strcmp(out, "a-b-c (d)") == 0);
    CHECK(learned_clean_name("tab\there  x", out, sizeof(out)) > 0 && strcmp(out, "tabhere x") == 0);
    CHECK(learned_clean_name("\xC3\xA9t\xC3\xA9", out, sizeof(out)) == 1 && strcmp(out, "t") == 0);
    CHECK(learned_clean_name("   ", out, sizeof(out)) == 0 && out[0] == '\0');
    CHECK(learned_clean_name(NULL, out, sizeof(out)) == 0);
    CHECK(learned_clean_name("0123456789012345678901234567890123456789", out, sizeof(out)) == REMOTE_NAME_MAX - 1);
}

static void test_custom_names(const char *path)
{
    printf("custom names (%s)\n", path);
    remove(path);
    char name[REMOTE_NAME_MAX];
    IrDecoded d = { PROTO_SAMSUNG32, 0x07, 0x02, 0 };
    IrDecoded none = { PROTO_NONE, 0, 0, 0 };
    IrTiming t = { 3, { 900, 450, 560 } };

    learned_next_name(path, name, sizeof(name));
    CHECK(strcmp(name, "Learned 01") == 0);
    CHECK(learned_append(path, &d, NULL, 0, "TV Power", name, sizeof(name)) == 0);
    CHECK(strcmp(name, "TV Power") == 0);
    CHECK(learned_append(path, &d, NULL, 0, "TV Power", name, sizeof(name)) == 0);
    CHECK(strcmp(name, "TV Power 2") == 0);
    CHECK(learned_append(path, &none, &t, 40000, "a = b", name, sizeof(name)) == 0);
    CHECK(strcmp(name, "a - b") == 0);
    CHECK(learned_append(path, &d, NULL, 0, "   ", name, sizeof(name)) == 0);
    CHECK(strcmp(name, "Learned 04") == 0);
    learned_next_name(path, name, sizeof(name));
    CHECK(strcmp(name, "Learned 05") == 0);
    /* A long taken name is shortened to make room for the suffix. */
    CHECK(learned_append(path, &d, NULL, 0, "0123456789012345678901234567890", name, sizeof(name)) == 0);
    CHECK(learned_append(path, &d, NULL, 0, "0123456789012345678901234567890", name, sizeof(name)) == 0);
    CHECK(strcmp(name, "01234567890123456789012345678 2") == 0);

    CHECK(remote_load_file(&g_r, path) == 0);
    CHECK(g_r.button_count == 6);
    CHECK(g_r.buttons[2].protocol == PROTO_RAW && g_r.buttons[2].carrier_hz == 40000);
    CHECK(strcmp(g_r.buttons[2].name, "a - b") == 0);
    remove(path);
}

int main(int argc, char **argv)
{
    test_format();
    test_append(argc > 1 ? argv[1] : "learned_test.txt");
    test_clean_name();
    test_custom_names(argc > 1 ? argv[1] : "learned_test.txt");
    printf("%d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
