#ifndef BEAMPSP_IR_PROTOCOL_H
#define BEAMPSP_IR_PROTOCOL_H

/* IR protocols known to BeamPSP (see docs/remote-format.md). */
typedef enum {
    PROTO_NONE = 0,
    PROTO_SAMSUNG32,
    PROTO_NEC,
    PROTO_NECX,
    PROTO_SONY12,
    PROTO_SONY15,
    PROTO_SONY20,
    PROTO_RC5,
    PROTO_RC6,
    PROTO_RAW,
    PROTO_COUNT
} IrProtocol;

typedef struct {
    const char *name;       /* name used in remote files */
    unsigned int max_address;
    unsigned int max_command;
    int carrier_hz;         /* default carrier */
    int repeat;             /* default frames per press */
    int implemented;        /* 1 if the encoder exists */
} IrProtocolInfo;

/* Info for a protocol, or NULL for PROTO_NONE / out of range. */
const IrProtocolInfo *ir_protocol_info(IrProtocol p);

/* Case-insensitive lookup by name. Returns PROTO_NONE if unknown. */
IrProtocol ir_protocol_from_name(const char *name);

#endif
