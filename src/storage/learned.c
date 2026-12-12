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

int learned_format_value(char *out, int size, const IrDecoded *d, const IrTiming *t)
{
    int len;
    if (d && d->protocol != PROTO_NONE && d->protocol != PROTO_RAW) {
        len = snprintf(out, (size_t)size, "%s 0x%02X 0x%02X",
                       ir_protocol_info(d->protocol)->name, d->address, d->command);
        return len < size ? len : -1;
    }
    if (!t || t->count < 1 || t->count > REMOTE_RAW_MAX)
        return -1;
    len = snprintf(out, (size_t)size, "raw %d", LEARNED_RAW_CARRIER);
    for (int i = 0; i < t->count && len < size; i++)
        len += snprintf(out + len, (size_t)(size - len), " %d", t->us[i] > 0 ? t->us[i] : 1);
    return len < size ? len : -1;
}

static int name_taken(const Remote *r, const char *name)
{
    for (int i = 0; i < r->button_count; i++)
        if (strcmp(r->buttons[i].name, name) == 0)
            return 1;
    return 0;
}

int learned_append(const char *path, const IrDecoded *d, const IrTiming *t,
                   char *name_out, int name_size)
{
    static Remote r;
    static char value[REMOTE_LINE_MAX];

    if (learned_format_value(value, sizeof(value), d, t) < 0)
        return -3;

    /* Does the file exist, and does it end with a newline? */
    int exists = 0, needs_newline = 0;
    FILE *f = fopen(path, "rb");
    if (f) {
        exists = 1;
        if (fseek(f, -1, SEEK_END) == 0) {
            int c = fgetc(f);
            needs_newline = c != '\n' && c != EOF;
        }
        fclose(f);
    }

    memset(&r, 0, sizeof(r));
    if (exists) {
        remote_load_file(&r, path);
        if (r.button_count >= REMOTE_MAX_BUTTONS)
            return -2;
    }

    char name[REMOTE_NAME_MAX];
    int n = r.button_count + 1;
    do {
        snprintf(name, sizeof(name), "Learned %02d", n++);
    } while (name_taken(&r, name));

    f = fopen(path, exists ? "ab" : "wb");
    if (!f)
        return -1;
    int ok = 1;
    if (!exists)
        ok = fputs(k_header, f) >= 0;
    else if (needs_newline)
        ok = fputc('\n', f) != EOF;
    ok = ok && fprintf(f, "%s = %s\n", name, value) > 0;
    ok = (fclose(f) == 0) && ok;
    if (!ok)
        return -1;

    if (name_out && name_size > 0)
        snprintf(name_out, (size_t)name_size, "%s", name);
    return 0;
}
