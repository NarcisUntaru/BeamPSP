#include "remote.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CARRIER_MIN 20000
#define CARRIER_MAX 60000
#define REPEAT_MIN  1
#define REPEAT_MAX  10
#define MAX_TOKENS  (REMOTE_RAW_MAX * 2 + 8)  /* Pronto: header + once + repeat */

typedef enum { SECTION_HEADER, SECTION_BUTTONS, SECTION_UNKNOWN } Section;

static void add_error(Remote *r, int line, const char *fmt, ...)
{
    if (r->error_count < REMOTE_MAX_ERRORS) {
        RemoteError *e = &r->errors[r->error_count];
        va_list ap;
        va_start(ap, fmt);
        vsnprintf(e->message, sizeof(e->message), fmt, ap);
        va_end(ap);
        e->line = line;
    }
    r->error_count++;
}

/* Trim leading/trailing whitespace in place; returns the new start. */
static char *trim(char *s)
{
    while (isspace((unsigned char)*s))
        s++;
    char *end = s + strlen(s);
    while (end > s && isspace((unsigned char)end[-1]))
        *--end = '\0';
    return s;
}

static int equals_nocase(const char *a, const char *b)
{
    for (; *a && *b; a++, b++)
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b))
            return 0;
    return *a == *b;
}

/* Decimal or 0x-hex, no sign, no trailing garbage. */
static int parse_uint(const char *s, unsigned int *out)
{
    if (!isdigit((unsigned char)*s))
        return 0;
    char *end;
    int base = (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) ? 16 : 10;
    unsigned long v = strtoul(s, &end, base);
    if (end == s || *end != '\0' || (base == 16 && end == s + 2) || v > 0xFFFFFFFFUL)
        return 0;
    *out = (unsigned int)v;
    return 1;
}

/* Split on whitespace in place. Returns the token count (max `max`). */
static int tokenize(char *s, char **tokens, int max)
{
    int n = 0;
    while (*s) {
        while (isspace((unsigned char)*s))
            s++;
        if (!*s)
            break;
        if (n == max)
            return max + 1; /* too many */
        tokens[n++] = s;
        while (*s && !isspace((unsigned char)*s))
            s++;
        if (*s)
            *s++ = '\0';
    }
    return n;
}

static int check_range(Remote *r, int line, IrProtocol p, unsigned int addr, unsigned int cmd)
{
    const IrProtocolInfo *info = ir_protocol_info(p);
    if (addr > info->max_address) {
        add_error(r, line, "address 0x%X too big for %s (max 0x%X)", addr, info->name, info->max_address);
        return 0;
    }
    if (cmd > info->max_command) {
        add_error(r, line, "command 0x%X too big for %s (max 0x%X)", cmd, info->name, info->max_command);
        return 0;
    }
    return 1;
}

static void parse_header_line(Remote *r, int line, const char *key, const char *value)
{
    unsigned int v;

    if (equals_nocase(key, "name")) {
        if (strlen(value) >= REMOTE_NAME_MAX)
            add_error(r, line, "name longer than %d chars", REMOTE_NAME_MAX - 1);
        snprintf(r->name, sizeof(r->name), "%s", value);
    } else if (equals_nocase(key, "protocol")) {
        r->protocol = ir_protocol_from_name(value);
        if (r->protocol == PROTO_NONE)
            add_error(r, line, "unknown protocol '%s'", value);
    } else if (equals_nocase(key, "address")) {
        if (!parse_uint(value, &v))
            add_error(r, line, "bad address '%s'", value);
        else {
            r->address = v;
            r->has_address = 1;
        }
    } else if (equals_nocase(key, "carrier")) {
        if (!parse_uint(value, &v) || v < CARRIER_MIN || v > CARRIER_MAX)
            add_error(r, line, "carrier must be %d..%d Hz", CARRIER_MIN, CARRIER_MAX);
        else
            r->carrier_hz = (int)v;
    } else if (equals_nocase(key, "repeat")) {
        if (!parse_uint(value, &v) || v < REPEAT_MIN || v > REPEAT_MAX)
            add_error(r, line, "repeat must be %d..%d", REPEAT_MIN, REPEAT_MAX);
        else
            r->repeat = (int)v;
    } else {
        add_error(r, line, "unknown key '%s'", key);
    }
}

static void parse_raw_button(Remote *r, int line, RemoteButton *b, char **tok, int n)
{
    unsigned int v;

    if (n < 3) {
        add_error(r, line, "raw needs a carrier and at least one duration");
        return;
    }
    if (!parse_uint(tok[1], &v) || v < CARRIER_MIN || v > CARRIER_MAX) {
        add_error(r, line, "raw carrier must be %d..%d Hz", CARRIER_MIN, CARRIER_MAX);
        return;
    }
    int count = n - 2;
    if (count > REMOTE_RAW_MAX) {
        add_error(r, line, "raw has more than %d durations", REMOTE_RAW_MAX);
        return;
    }
    if (r->raw_used + count > REMOTE_RAW_POOL) {
        add_error(r, line, "too many raw durations in this file");
        return;
    }
    for (int i = 0; i < count; i++) {
        unsigned int us;
        if (!parse_uint(tok[2 + i], &us) || us == 0 || us > 1000000) {
            add_error(r, line, "bad raw duration '%s'", tok[2 + i]);
            return;
        }
        r->raw_pool[r->raw_used + i] = (int)us;
    }

    b->protocol = PROTO_RAW;
    b->carrier_hz = (int)v;
    b->raw_offset = r->raw_used;
    b->raw_count = count;
    r->raw_used += count;
    r->button_count++;
}

/* Exactly four hex digits, as in Pronto codes. */
static int parse_hex4(const char *s, unsigned int *out)
{
    unsigned int v = 0;
    for (int i = 0; i < 4; i++) {
        char c = s[i];
        int d;
        if (c >= '0' && c <= '9')
            d = c - '0';
        else if (c >= 'a' && c <= 'f')
            d = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F')
            d = c - 'A' + 10;
        else
            return 0;
        v = (v << 4) | (unsigned int)d;
    }
    if (s[4] != '\0')
        return 0;
    *out = v;
    return 1;
}

/* Pronto carrier cycles -> us for frequency code `freq` (period = freq * 0.241246 us). */
static int pronto_us(unsigned int cycles, unsigned int freq)
{
    return (int)(((unsigned long long)cycles * freq * 241246ULL + 500000ULL) / 1000000ULL);
}

/*
 * pronto <words...>: 0000 (learned, -> raw with once/repeat sequences),
 * 5000 (RC5) and 5001 (RC6 mode 0).
 */
static void parse_pronto_button(Remote *r, int line, RemoteButton *b, char **tok, int n)
{
    static unsigned int w[MAX_TOKENS];
    int count = n - 1;

    if (count < 4) {
        add_error(r, line, "pronto code too short");
        return;
    }
    for (int i = 0; i < count; i++) {
        if (!parse_hex4(tok[1 + i], &w[i])) {
            add_error(r, line, "bad pronto word '%s' (need 4 hex digits)", tok[1 + i]);
            return;
        }
    }

    unsigned int type = w[0], freq = w[1], once = w[2], rep = w[3];
    if (freq == 0) {
        add_error(r, line, "pronto frequency is 0");
        return;
    }
    int carrier = (int)((4145146UL + freq / 2) / freq);

    if (type == 0x5000 || type == 0x5001) {
        /* Philips codes: system (address) and command after the header. */
        if (count != 6 || once != 0 || rep != 1) {
            add_error(r, line, "pronto %04X must be: %04X freq 0000 0001 system command", type, type);
            return;
        }
        IrProtocol p = type == 0x5000 ? PROTO_RC5 : PROTO_RC6;
        if (!check_range(r, line, p, w[4], w[5]))
            return;
        b->protocol = p;
        b->address = w[4];
        b->command = w[5];
        r->button_count++;
        return;
    }
    if (type != 0x0000) {
        add_error(r, line, "pronto type %04X not supported (only 0000, 5000, 5001)", type);
        return;
    }

    if (count != 4 + 2 * (int)(once + rep)) {
        add_error(r, line, "pronto length mismatch: header says %u+%u pairs, got %d words",
                  once, rep, count - 4);
        return;
    }
    if (once + rep == 0) {
        add_error(r, line, "pronto code has no bursts");
        return;
    }
    if (carrier < CARRIER_MIN || carrier > CARRIER_MAX) {
        add_error(r, line, "pronto carrier %d Hz out of range", carrier);
        return;
    }
    if ((int)once * 2 > REMOTE_RAW_MAX || (int)rep * 2 > REMOTE_RAW_MAX) {
        add_error(r, line, "pronto sequence longer than %d durations", REMOTE_RAW_MAX);
        return;
    }
    if (r->raw_used + 2 * (int)(once + rep) > REMOTE_RAW_POOL) {
        add_error(r, line, "too many raw durations in this file");
        return;
    }
    for (int i = 4; i < count; i++) {
        if (w[i] == 0) {
            add_error(r, line, "pronto burst of length 0");
            return;
        }
    }

    int base = r->raw_used;
    for (int i = 4; i < count; i++)
        r->raw_pool[base + i - 4] = pronto_us(w[i], freq);

    b->protocol = PROTO_RAW;
    b->carrier_hz = carrier;
    if (once > 0) {
        b->raw_offset = base;
        b->raw_count = 2 * (int)once;
        b->raw_repeat_offset = base + 2 * (int)once;
        b->raw_repeat_count = 2 * (int)rep;
    } else {
        /* Only a repeat sequence: send it for the first frame too. */
        b->raw_offset = base;
        b->raw_count = 2 * (int)rep;
    }
    r->raw_used += 2 * (int)(once + rep);
    r->button_count++;
}

static void parse_button_line(Remote *r, int line, const char *name, char *value)
{
    if (r->button_count >= REMOTE_MAX_BUTTONS) {
        add_error(r, line, "more than %d buttons", REMOTE_MAX_BUTTONS);
        return;
    }
    if (name[0] == '\0') {
        add_error(r, line, "button without a name");
        return;
    }
    if (strlen(name) >= REMOTE_NAME_MAX)
        add_error(r, line, "button name longer than %d chars", REMOTE_NAME_MAX - 1);

    RemoteButton *b = &r->buttons[r->button_count];
    memset(b, 0, sizeof(*b));
    snprintf(b->name, sizeof(b->name), "%s", name);

    static char *tok[MAX_TOKENS];
    int n = tokenize(value, tok, MAX_TOKENS);
    if (n == 0) {
        add_error(r, line, "button '%s' has no code", name);
        return;
    }
    if (n > MAX_TOKENS) {
        add_error(r, line, "button '%s' has too many values", name);
        return;
    }

    if (n >= 2 && equals_nocase(tok[0], "raw")) {
        parse_raw_button(r, line, b, tok, n);
        return;
    }
    if (n >= 2 && equals_nocase(tok[0], "pronto")) {
        parse_pronto_button(r, line, b, tok, n);
        return;
    }

    IrProtocol p;
    unsigned int addr, cmd;
    if (n == 1) {
        if (r->protocol == PROTO_NONE || r->protocol == PROTO_RAW) {
            add_error(r, line, "button '%s' needs a protocol (none in header)", name);
            return;
        }
        if (!r->has_address) {
            add_error(r, line, "button '%s' needs an address (none in header)", name);
            return;
        }
        p = r->protocol;
        addr = r->address;
        if (!parse_uint(tok[0], &cmd)) {
            add_error(r, line, "bad command '%s'", tok[0]);
            return;
        }
    } else if (n == 3) {
        p = ir_protocol_from_name(tok[0]);
        if (p == PROTO_NONE || p == PROTO_RAW) {
            add_error(r, line, "unknown protocol '%s'", tok[0]);
            return;
        }
        if (!parse_uint(tok[1], &addr)) {
            add_error(r, line, "bad address '%s'", tok[1]);
            return;
        }
        if (!parse_uint(tok[2], &cmd)) {
            add_error(r, line, "bad command '%s'", tok[2]);
            return;
        }
    } else {
        add_error(r, line, "button '%s': expected <command> or <protocol> <address> <command>", name);
        return;
    }

    if (!check_range(r, line, p, addr, cmd))
        return;
    b->protocol = p;
    b->address = addr;
    b->command = cmd;
    r->button_count++;
}

static void parse_line(Remote *r, int line, char *text, Section *section)
{
    char *hash = strchr(text, '#');
    if (hash)
        *hash = '\0';
    char *s = trim(text);
    if (*s == '\0')
        return;

    if (*s == '[') {
        size_t len = strlen(s);
        if (s[len - 1] != ']') {
            add_error(r, line, "bad section line");
            *section = SECTION_UNKNOWN;
            return;
        }
        s[len - 1] = '\0';
        char *sec = trim(s + 1);
        if (equals_nocase(sec, "buttons")) {
            if (*section == SECTION_BUTTONS)
                add_error(r, line, "[buttons] appears twice");
            *section = SECTION_BUTTONS;
        } else {
            add_error(r, line, "unknown section [%s]", sec);
            *section = SECTION_UNKNOWN;
        }
        return;
    }

    if (*section == SECTION_UNKNOWN)
        return; /* already reported at the section line */

    char *eq = strchr(s, '=');
    if (!eq) {
        add_error(r, line, "expected 'key = value'");
        return;
    }
    *eq = '\0';
    char *key = trim(s);
    char *value = trim(eq + 1);

    if (*section == SECTION_HEADER) {
        if (*value == '\0') {
            add_error(r, line, "'%s' has no value", key);
            return;
        }
        parse_header_line(r, line, key, value);
    } else {
        parse_button_line(r, line, key, value);
    }
}

int remote_parse(Remote *r, const char *text, int len)
{
    memset(r, 0, sizeof(*r));
    Section section = SECTION_HEADER;
    static char buf[REMOTE_LINE_MAX];
    int line = 0;
    int pos = 0;

    /* Skip a UTF-8 byte order mark. */
    if (len >= 3 && (unsigned char)text[0] == 0xEF &&
        (unsigned char)text[1] == 0xBB && (unsigned char)text[2] == 0xBF)
        pos = 3;

    while (pos < len) {
        line++;
        int start = pos;
        while (pos < len && text[pos] != '\n')
            pos++;
        int n = pos - start;
        if (pos < len)
            pos++; /* skip '\n' */
        if (n > 0 && text[start + n - 1] == '\r')
            n--;

        if (n >= REMOTE_LINE_MAX) {
            add_error(r, line, "line longer than %d chars", REMOTE_LINE_MAX - 1);
            continue;
        }
        memcpy(buf, text + start, n);
        buf[n] = '\0';
        parse_line(r, line, buf, &section);
    }

    if (r->name[0] == '\0')
        add_error(r, 0, "missing 'name'");
    if (r->protocol == PROTO_NONE)
        add_error(r, 0, "missing 'protocol'");
    else if (r->protocol != PROTO_RAW && !r->has_address)
        add_error(r, 0, "missing 'address'");
    else if (r->protocol != PROTO_RAW)
        check_range(r, 0, r->protocol, r->address, 0);
    if (section == SECTION_HEADER)
        add_error(r, 0, "missing [buttons] section");
    else if (r->button_count == 0)
        add_error(r, 0, "no valid buttons");

    return r->error_count;
}

int remote_load_file(Remote *r, const char *path)
{
    static char text[REMOTE_FILE_MAX];

    FILE *f = fopen(path, "rb");
    if (!f) {
        memset(r, 0, sizeof(*r));
        add_error(r, 0, "cannot open file");
        return r->error_count;
    }
    size_t len = fread(text, 1, sizeof(text), f);
    int too_big = !feof(f);
    fclose(f);

    remote_parse(r, text, (int)len);
    if (too_big)
        add_error(r, 0, "file bigger than %d KB, rest ignored", REMOTE_FILE_MAX / 1024);
    return r->error_count;
}

int remote_button_carrier(const Remote *r, const RemoteButton *b)
{
    if (b->protocol == PROTO_RAW)
        return b->carrier_hz;
    if (r->carrier_hz > 0 && b->protocol == r->protocol)
        return r->carrier_hz;
    return ir_protocol_info(b->protocol)->carrier_hz;
}

int remote_button_repeat(const Remote *r, const RemoteButton *b)
{
    if (r->repeat > 0)
        return r->repeat;
    return ir_protocol_info(b->protocol)->repeat;
}
