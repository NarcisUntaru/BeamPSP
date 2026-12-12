#include "learned.h"
#include "remote.h"

#include <stdio.h>
#include <string.h>

static const char k_header[] =
    "# Buttons learned on the PSP (Learn screen).\n"
    "# Rename them freely, or move the lines to another remote file.\n"
    "name     = Learned\n"
    "protocol = raw\n"
    "\n"
    "[buttons]\n";

static Remote g_remote; /* existing file, for counting and name checks */

int learned_format_value(char *out, int size, const IrDecoded *d, const IrTiming *t,
                         int carrier_hz)
{
    int len;
    if (d && d->protocol != PROTO_NONE && d->protocol != PROTO_RAW) {
        len = snprintf(out, (size_t)size, "%s 0x%02X 0x%02X",
                       ir_protocol_info(d->protocol)->name, d->address, d->command);
        return len < size ? len : -1;
    }
    if (!t || t->count < 1 || t->count > REMOTE_RAW_MAX)
        return -1;
    len = snprintf(out, (size_t)size, "raw %d", carrier_hz > 0 ? carrier_hz : LEARNED_RAW_CARRIER);
    for (int i = 0; i < t->count && len < size; i++)
        len += snprintf(out + len, (size_t)(size - len), " %d", t->us[i] > 0 ? t->us[i] : 1);
    return len < size ? len : -1;
}

int learned_clean_name(const char *in, char *out, int size)
{
    int max = size - 1 < REMOTE_NAME_MAX - 1 ? size - 1 : REMOTE_NAME_MAX - 1;
    int len = 0;
    if (size <= 0)
        return 0;
    for (const char *p = in ? in : ""; *p && len < max; p++) {
        unsigned char c = (unsigned char)*p;
        if (c < 0x20 || c > 0x7E)
            continue;
        if (c == '=' || c == '#')
            c = '-';
        else if (c == '[')
            c = '(';
        else if (c == ']')
            c = ')';
        if (c == ' ' && (len == 0 || out[len - 1] == ' '))
            continue; /* no leading or double spaces */
        out[len++] = (char)c;
    }
    while (len > 0 && out[len - 1] == ' ')
        len--;
    out[len] = '\0';
    return len;
}

static int name_taken(const Remote *r, const char *name)
{
    for (int i = 0; i < r->button_count; i++)
        if (strcmp(r->buttons[i].name, name) == 0)
            return 1;
    return 0;
}

/* Load `path` into g_remote; returns 1 if the file exists. */
static int load_existing(const char *path)
{
    memset(&g_remote, 0, sizeof(g_remote));
    FILE *f = fopen(path, "rb");
    if (!f)
        return 0;
    fclose(f);
    remote_load_file(&g_remote, path);
    return 1;
}

static void default_name(char *out, int size)
{
    int n = g_remote.button_count + 1;
    do {
        snprintf(out, (size_t)size, "Learned %02d", n++);
    } while (name_taken(&g_remote, out));
}

void learned_next_name(const char *path, char *out, int size)
{
    load_existing(path);
    default_name(out, size);
}

/* `base`, or `base 2`, `base 3`, ... (base shortened to fit) if taken. */
static void unique_name(const char *base, char *out, int size)
{
    snprintf(out, (size_t)size, "%s", base);
    for (int n = 2; name_taken(&g_remote, out) && n < 1000; n++) {
        char suffix[8];
        int slen = snprintf(suffix, sizeof(suffix), " %d", n);
        int keep = (int)strlen(base);
        if (keep > size - 1 - slen)
            keep = size - 1 - slen;
        snprintf(out, (size_t)size, "%.*s%s", keep, base, suffix);
    }
}

int learned_append(const char *path, const IrDecoded *d, const IrTiming *t, int carrier_hz,
                   const char *name, char *name_out, int name_size)
{
    static char value[REMOTE_LINE_MAX];

    if (learned_format_value(value, sizeof(value), d, t, carrier_hz) < 0)
        return -3;

    int exists = load_existing(path);
    if (g_remote.button_count >= REMOTE_MAX_BUTTONS)
        return -2;

    /* Does the file end with a newline? */
    int needs_newline = 0;
    if (exists) {
        FILE *f = fopen(path, "rb");
        if (f && fseek(f, -1, SEEK_END) == 0) {
            int c = fgetc(f);
            needs_newline = c != '\n' && c != EOF;
        }
        if (f)
            fclose(f);
    }

    char clean[REMOTE_NAME_MAX], final[REMOTE_NAME_MAX];
    if (learned_clean_name(name, clean, sizeof(clean)) > 0)
        unique_name(clean, final, sizeof(final));
    else
        default_name(final, sizeof(final));

    FILE *f = fopen(path, exists ? "ab" : "wb");
    if (!f)
        return -1;
    int ok = 1;
    if (!exists)
        ok = fputs(k_header, f) >= 0;
    else if (needs_newline)
        ok = fputc('\n', f) != EOF;
    ok = ok && fprintf(f, "%s = %s\n", final, value) > 0;
    ok = (fclose(f) == 0) && ok;
    if (!ok)
        return -1;

    if (name_out && name_size > 0)
        snprintf(name_out, (size_t)name_size, "%s", final);
    return 0;
}
