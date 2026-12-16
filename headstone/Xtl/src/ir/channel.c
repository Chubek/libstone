#include "channel.h"

/* The second drain ensures the callback never precedes buffered output.
 * Yield after each transfer to bound work per event. */
static const Xtl_ChannelInstruction copy_ops[] = {
    {XTL_CH_CHECK, 0}, {XTL_CH_DRAIN, 0}, {XTL_CH_CHECK, 0},
    {XTL_CH_TRANSFER, 0}, {XTL_CH_DRAIN, 0}, {XTL_CH_CHECK, 0},
    {XTL_CH_YIELD, 1}
};

const Xtl_ChannelProgram *Xtl_ChannelCopyProgram(void)
{
    static const Xtl_ChannelProgram program = {
        copy_ops, sizeof(copy_ops) / sizeof(copy_ops[0])
    };
    return &program;
}
