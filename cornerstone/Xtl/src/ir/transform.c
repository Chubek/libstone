#include "channel.h"

int Xtl_ChannelLower(Xtl_ChannelMachine *machine, const Xtl_ChannelProgram *program)
{
    if (!program || !program->ops || !program->length ||
        program->length > XTL_CHANNEL_MAX_STATES) return 0;
    for (unsigned i = 0; i < program->length; i++) {
        Xtl_ChannelInstruction instruction = program->ops[i];
        if (instruction.op < XTL_CH_CHECK || instruction.op > XTL_CH_YIELD ||
            (instruction.op == XTL_CH_YIELD && instruction.target >= program->length) ||
            (instruction.op != XTL_CH_YIELD && i + 1 == program->length))
            return 0;
        machine->states[i].action = instruction.op;
        machine->states[i].next = instruction.op == XTL_CH_YIELD ? instruction.target : i + 1;
    }
    machine->count = program->length;
    machine->pc = 0;
    return 1;
}

int Xtl_ChannelResume(Xtl_ChannelMachine *machine, const Xtl_ChannelActions *actions,
                      void *context)
{
    for (;;) {
        Xtl_ChannelState state = machine->states[machine->pc];
        switch (state.action) {
        case XTL_CH_CHECK:
            if (actions->complete(context)) return 1;
            machine->pc = state.next;
            break;
        case XTL_CH_DRAIN: {
            int status = actions->drain(context);
            if (status < 0) return 1;
            if (!status) return 0;
            machine->pc = state.next;
            break;
        }
        case XTL_CH_TRANSFER:
            if (actions->transfer(context) < 0) return 1;
            machine->pc = state.next;
            break;
        case XTL_CH_YIELD:
            machine->pc = state.next;
            return 0;
        }
    }
}
