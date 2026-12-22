#ifndef TRIA_CCAMR_H
#define TRIA_CCAMR_H

namespace ccamr {
class State;
class Value;
}

/* CCAMR native library entry point. Build tria_ccamr.cpp and the C Tria
   engine into tria.so with the host's CCAMR headers and C++ ABI. Load it
   with meta.load_library("tria"); the host must enable native modules and
   keep the library loaded until the VM and its values are destroyed.

   Lua: tria.parse(grammar, input [, start]) returns a 1-based preorder array
   of captures. Each capture has name, begin, end, and next fields. The byte
   offsets [begin, end) are zero-based; next is the first 1-based index after
   the subtree (possibly #captures + 1). Read matched text with
   string.sub(input, node.begin + 1, node["end"]).

   Grammar and input are strings, with no embedded NUL. An absent or nil
   start selects the first rule. Parsing consumes all input. On failure,
   parse raises a Lua error that includes the Tria diagnostic when available.
   The host's source_bytes and tokens limits cap argument sizes and the number
   of returned captures, respectively. */
extern "C" void ccamr_library_v1(ccamr::State* state, ccamr::Value* result);

#endif
