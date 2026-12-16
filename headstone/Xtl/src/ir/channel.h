#ifndef XTL_IR_CHANNEL_H
#define XTL_IR_CHANNEL_H

/* A channel-copy program is independent of the channel driver's representation.
 * The lowering gives every suspension point a persistent continuation. */
typedef enum {
    XTL_CH_CHECK, XTL_CH_DRAIN, XTL_CH_TRANSFER, XTL_CH_YIELD
} Xtl_ChannelOp;

typedef struct {
    Xtl_ChannelOp op;
    /* Continuation after a yield; ignored by other operations. */
    unsigned target;
} Xtl_ChannelInstruction;

typedef struct {
    const Xtl_ChannelInstruction *ops;
    unsigned length;
} Xtl_ChannelProgram;

enum { XTL_CHANNEL_MAX_STATES = 16 };

typedef struct {
    Xtl_ChannelOp action;
    unsigned next;
} Xtl_ChannelState;

typedef struct {
    Xtl_ChannelState states[XTL_CHANNEL_MAX_STATES];
    unsigned count;
    unsigned pc;
} Xtl_ChannelMachine;

typedef struct {
    int (*complete)(void *);
    /* drain: negative = error, zero = blocked, positive = drained */
    int (*drain)(void *);
    /* transfer: negative = fatal, otherwise one bounded transfer */
    int (*transfer)(void *);
} Xtl_ChannelActions;

const Xtl_ChannelProgram *Xtl_ChannelCopyProgram(void);
int Xtl_ChannelLower(Xtl_ChannelMachine *, const Xtl_ChannelProgram *);
/* Returns nonzero when finished; zero means resume on a later event. */
int Xtl_ChannelResume(Xtl_ChannelMachine *, const Xtl_ChannelActions *, void *);

#endif
