/* Host unit tests for the remote file parser (src/storage/remote.c). */
#include <stdio.h>
#include <string.h>

#include "storage/remote.h"

static int g_failed = 0;
static int g_checks = 0;

#define CHECK(cond) do { \
    g_checks++; \
    if (!(cond)) { g_failed++; printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } \
} while (0)

static Remote r;

static int parse(const char *text)
{
    return remote_parse(&r, text, (int)strlen(text));
}

static void dump_errors(void)
{
    for (int i = 0; i < r.error_count && i < REMOTE_MAX_ERRORS; i++)
        printf("    line %d: %s\n", r.errors[i].line, r.errors[i].message);
}

/* True if some error is on `line` and contains `text`. */
static int has_error(int line, const char *text)
{
    for (int i = 0; i < r.error_count && i < REMOTE_MAX_ERRORS; i++)
        if (r.errors[i].line == line && strstr(r.errors[i].message, text))
            return 1;
    dump_errors();
    return 0;
}

static void test_samsung_file(const char *path)
{
    printf("samsung_tv.txt\n");
    int errors = remote_load_file(&r, path);
    if (errors)
        dump_errors();
    CHECK(errors == 0);
    CHECK(strcmp(r.name, "Samsung TV") == 0);
    CHECK(r.protocol == PROTO_SAMSUNG32);
    CHECK(r.has_address && r.address == 0x07);
    CHECK(r.button_count == 31);
    CHECK(strcmp(r.buttons[0].name, "Power") == 0);
    CHECK(r.buttons[0].protocol == PROTO_SAMSUNG32);
    CHECK(r.buttons[0].address == 0x07 && r.buttons[0].command == 0x02);
    CHECK(strcmp(r.buttons[2].name, "Vol +") == 0 && r.buttons[2].command == 0x07);
    CHECK(remote_button_carrier(&r, &r.buttons[0]) == 38000);
    CHECK(remote_button_repeat(&r, &r.buttons[0]) == 3);
}

static void test_doc_example(void)
{
    printf("doc example (mixed protocols, raw)\n");
    int errors = parse(
        "# Samsung TV\n"
        "name     = Samsung TV\n"
        "protocol = samsung32\n"
        "address  = 0x07\n"
        "\n"
        "[buttons]\n"
        "Power  = 0x02\n"
        "Vol +  = 0x07\n"
        "Vol -  = 0x0B\n"
        "Input  = nec 0x04 0x08          # different protocol for one button\n"
        "Light  = raw 38000 9000 4500 560 560 560 1690 560\n");
    if (errors)
        dump_errors();
    CHECK(errors == 0);
    CHECK(r.button_count == 5);
    RemoteButton *in = &r.buttons[3];
    CHECK(strcmp(in->name, "Input") == 0);
    CHECK(in->protocol == PROTO_NEC && in->address == 0x04 && in->command == 0x08);
    CHECK(remote_button_carrier(&r, in) == 38000);
    CHECK(remote_button_repeat(&r, in) == 1);
    RemoteButton *raw = &r.buttons[4];
    CHECK(raw->protocol == PROTO_RAW && raw->carrier_hz == 38000 && raw->raw_count == 7);
    CHECK(r.raw_pool[raw->raw_offset] == 9000 && r.raw_pool[raw->raw_offset + 6] == 560);
}

static void test_crlf_bom_case(void)
{
    printf("CRLF, BOM, key case, header overrides\n");
    int errors = parse(
        "\xEF\xBB\xBF" "NAME = LG\r\n"
        "Protocol = NECX\r\n"
        "Address = 0x1234\r\n"
        "carrier = 36000\r\n"
        "REPEAT = 2\r\n"
        "[Buttons]\r\n"
        "  On / Off   =   255  \r\n");
    if (errors)
        dump_errors();
    CHECK(errors == 0);
    CHECK(strcmp(r.name, "LG") == 0);
    CHECK(r.protocol == PROTO_NECX && r.address == 0x1234);
    CHECK(r.button_count == 1 && strcmp(r.buttons[0].name, "On / Off") == 0);
    CHECK(r.buttons[0].command == 255);
    CHECK(remote_button_carrier(&r, &r.buttons[0]) == 36000);
    CHECK(remote_button_repeat(&r, &r.buttons[0]) == 2);
}

static const char *k_header = "name = T\nprotocol = samsung32\naddress = 7\n[buttons]\n";

static void expect_button_error(const char *button_line, const char *text)
{
    char buf[512];
    snprintf(buf, sizeof(buf), "%sOK = 1\n%s\n", k_header, button_line);
    parse(buf);
    CHECK(r.button_count == 1);          /* the good button survives */
    CHECK(has_error(6, text));
}

static void test_errors(void)
{
    printf("errors\n");

    parse("name = T\nprotocol = samsung32\naddress = 7\ncolor = red\n[buttons]\nA = 1\n");
    CHECK(r.error_count == 1 && has_error(4, "unknown key"));

    parse("name = T\nprotocol = foo\naddress = 7\n[buttons]\nA = 1\n");
    CHECK(has_error(2, "unknown protocol"));

    parse("name = T\nprotocol = samsung32\naddress = 0x100\n[buttons]\nA = 1\n");
    CHECK(has_error(0, "too big"));

    parse("protocol = samsung32\naddress = 7\n[buttons]\nA = 1\n");
    CHECK(has_error(0, "missing 'name'"));

    parse("name = T\nprotocol = samsung32\naddress = 7\n");
    CHECK(has_error(0, "missing [buttons]"));

    parse("name = T\nprotocol = samsung32\naddress = 7\n[buttons]\n# nothing\n");
    CHECK(has_error(0, "no valid buttons"));

    parse("name = T\nprotocol = samsung32\naddress = 7\n[keys]\nA = 1\n[buttons]\nB = 2\n");
    CHECK(has_error(4, "unknown section"));
    CHECK(r.button_count == 1 && strcmp(r.buttons[0].name, "B") == 0);

    parse("name = T\nprotocol = samsung32\naddress = 7\ncarrier = 99\n[buttons]\nA = 1\n");
    CHECK(has_error(4, "carrier"));

    expect_button_error("B = 0x1G", "bad command");
    expect_button_error("B = -1", "bad command");
    expect_button_error("B = 0x100", "too big");
    expect_button_error("B = foo 1 2", "unknown protocol");
    expect_button_error("B = nec 1", "expected");
    expect_button_error("B = sony12 0x20 1", "too big");
    expect_button_error("= 5", "without a name");
    expect_button_error("B =", "no code");
    expect_button_error("B 5", "key = value");
    expect_button_error("B = raw 38000", "at least one duration");
    expect_button_error("B = raw 1000 500", "carrier");
    expect_button_error("B = raw 38000 500 0", "bad raw duration");

    expect_button_error("B = pronto 0000 006D", "too short");
    expect_button_error("B = pronto 0000 006D 0001 0000 0156", "length mismatch");
    expect_button_error("B = pronto 0000 006D 0001 0000 156 00AB", "4 hex digits");
    expect_button_error("B = pronto 0000 0000 0001 0000 0156 00AB", "frequency is 0");
    expect_button_error("B = pronto 0100 006D 0001 0000 0156 00AB", "not supported");
    expect_button_error("B = pronto 0000 006D 0000 0000", "no bursts");
    expect_button_error("B = pronto 0000 006D 0001 0000 0156 0000", "length 0");
    expect_button_error("B = pronto 5000 0073 0000 0001 0020 000C", "too big");
    expect_button_error("B = pronto 5000 0073 0001 0000 0000 000C", "must be");

    /* Too many buttons. */
    char big[8192];
    int len = snprintf(big, sizeof(big), "%s", k_header);
    for (int i = 0; i < REMOTE_MAX_BUTTONS + 1; i++)
        len += snprintf(big + len, sizeof(big) - len, "B%d = %d\n", i, i);
    parse(big);
    CHECK(r.button_count == REMOTE_MAX_BUTTONS);
    CHECK(has_error(5 + REMOTE_MAX_BUTTONS, "more than"));

    /* Missing file. */
    remote_load_file(&r, "/nonexistent/remote.txt");
    CHECK(has_error(0, "cannot open"));
}

/* Files given after the first argument must parse without any error. */
static void test_clean_files(int argc, char **argv)
{
    if (argc <= 2)
        return;
    printf("clean files\n");
    for (int i = 2; i < argc; i++) {
        int errors = remote_load_file(&r, argv[i]);
        if (errors) {
            printf("  %s:\n", argv[i]);
            dump_errors();
        }
        CHECK(errors == 0);
        CHECK(r.button_count > 0);
    }
}

int main(int argc, char **argv)
{
    test_samsung_file(argc > 1 ? argv[1] : "remotes/samsung_tv.txt");
    test_doc_example();
    test_crlf_bom_case();
    test_errors();
    test_clean_files(argc, argv);

    printf("\n%d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
