#ifndef XTL_CHANNELS_INTERNAL_H
#define XTL_CHANNELS_INTERNAL_H

#include "xtl_tcl_channels.h"

int Xtl_ChannelIsBinary(Tcl_Channel channel);
int Xtl_ChannelCopy(Tcl_Interp *interp, Tcl_Channel input, Tcl_Channel output,
                    Tcl_WideInt limit, Tcl_Obj *callback);
int Xtl_ChannelEvent(Tcl_Interp *, Tcl_Channel, int, Tcl_Obj *);
Tcl_Channel Xtl_OpenPipeline(Tcl_Interp *, const char *, Tcl_Size, const char *);
int Xtl_PipelinePids(Tcl_Interp *, Tcl_Channel);

#endif
