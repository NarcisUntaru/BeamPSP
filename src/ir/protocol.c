#include "protocol.h"

#include <ctype.h>
#include <stddef.h>

static const IrProtocolInfo k_protocols[PROTO_COUNT] = {
    [PROTO_SAMSUNG32] = { "samsung32", 0xFF,   0xFF, 38000, 3, 1 },
    [PROTO_NEC]       = { "nec",       0xFF,   0xFF, 38000, 1, 1 },
    [PROTO_NECX]      = { "necx",      0xFFFF, 0xFF, 38000, 1, 1 },
    [PROTO_SONY12]    = { "sony12",    0x1F,   0x7F, 40000, 3, 1 },
    [PROTO_SONY15]    = { "sony15",    0xFF,   0x7F, 40000, 3, 1 },
    [PROTO_SONY20]    = { "sony20",    0x1FFF, 0x7F, 40000, 3, 1 },
    [PROTO_RC5]       = { "rc5",       0x1F,   0x7F, 36000, 1, 1 },
    [PROTO_RC6]       = { "rc6",       0xFF,   0xFF, 36000, 1, 1 },
    [PROTO_RAW]       = { "raw",       0,      0,    38000, 1, 1 },
};

const IrProtocolInfo *ir_protocol_info(IrProtocol p)
{
    if (p <= PROTO_NONE || p >= PROTO_COUNT)
        return NULL;
    return &k_protocols[p];
}

static int equals_nocase(const char *a, const char *b)
{
    for (; *a && *b; a++, b++)
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b))
            return 0;
    return *a == *b;
}

IrProtocol ir_protocol_from_name(const char *name)
{
    for (int p = PROTO_NONE + 1; p < PROTO_COUNT; p++)
        if (equals_nocase(name, k_protocols[p].name))
            return (IrProtocol)p;
    return PROTO_NONE;
}
