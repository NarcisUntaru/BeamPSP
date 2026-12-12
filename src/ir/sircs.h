#ifndef BEAMPSP_IR_SIRCS_H
#define BEAMPSP_IR_SIRCS_H

/* Sony SIRCS frame sizes supported by the PSP hardware. */
enum {
    SIRCS_12_BIT = 12, /* 7-bit command, 5-bit device  */
    SIRCS_15_BIT = 15, /* 7-bit command, 8-bit device  */
    SIRCS_20_BIT = 20  /* 7-bit command, 13-bit device */
};

/* How sceSircsSend gets called. */
typedef enum {
    SIRCS_PATH_NONE,   /* nothing worked */
    SIRCS_PATH_USER,   /* plain user-mode import */
    SIRCS_PATH_KERNEL  /* kernel address resolved via ARK, called via kubridge */
} SircsPath;

/*
 * Load the IrDA driver and figure out a working way to call sceSircsSend.
 * Writes diagnostics to the log. Returns the chosen path.
 */
SircsPath sircs_init(void);
void sircs_shutdown(void);
SircsPath sircs_path(void);
const char *sircs_path_name(SircsPath p);

/* Max device value for a given frame size. */
int sircs_max_device(int bits);

/*
 * Send a SIRCS code through the PSP IR port.
 * repeat: how many times the frame is transmitted (Sony devices want >= 3).
 * Returns the sceSircsSend result (< 0 on error).
 */
int sircs_send(int bits, int device, int command, int repeat);

#endif
