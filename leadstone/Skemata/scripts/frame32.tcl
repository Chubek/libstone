# Frame: big-endian unsigned 32-bit byte count followed by the payload.
set action [extens1bl skemata.action]
if {$action eq "generate"} {
    return {#ifndef SKEMATA_FRAME32_H
#define SKEMATA_FRAME32_H
#include <stdint.h>

static inline uint32_t skemata_frame32_length(const uint8_t header[4])
{
    return ((uint32_t)header[0] << 24) | ((uint32_t)header[1] << 16) |
           ((uint32_t)header[2] << 8) | (uint32_t)header[3];
}

static inline void skemata_frame32_write_length(uint8_t header[4], uint32_t length)
{
    header[0] = (uint8_t)(length >> 24);
    header[1] = (uint8_t)(length >> 16);
    header[2] = (uint8_t)(length >> 8);
    header[3] = (uint8_t)length;
}
#endif
}
}

set inputHex [extens1bl skemata.input_hex]
set size [expr {[string length $inputHex] / 2}]
if {$action eq "serialize"} {
    set headerHex [binary encode hex [binary format I $size]]
    return [extens1bl skemata.output_hex ${headerHex}${inputHex}]
}

set input [binary decode hex $inputHex]
if {[binary scan $input Iu payloadSize] != 1 || $payloadSize != $size - 4} {
    error "frame length does not match the payload"
}
if {$action eq "validate"} {
    return {}
}
return [extens1bl skemata.output_hex [string range $inputHex 8 end]]
