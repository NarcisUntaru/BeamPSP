#include "sircs.h"

#include <psptypes.h>
#include <pspsircs.h>

int sircs_max_device(int bits)
{
    switch (bits) {
    case SIRCS_12_BIT: return 0x1F;
    case SIRCS_15_BIT: return 0xFF;
    default:           return 0x1FFF;
    }
}

int sircs_send(int bits, int device, int command, int repeat)
{
    struct sircs_data sd;

    if (bits != SIRCS_12_BIT && bits != SIRCS_15_BIT && bits != SIRCS_20_BIT)
        return -1;
    if (repeat < 1)
        repeat = 1;

    sd.type = (u8)bits;
    sd.cmd = (u8)(command & 0x7F);
    sd.dev = (u16)(device & sircs_max_device(bits));

    return sceSircsSend(&sd, repeat);
}
