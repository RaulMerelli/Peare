/* SPDX-License-Identifier: MIT */
#include <stddef.h>

static const unsigned char payload[] =
    "Peare UPX fixture data: static recovery must preserve this payload. "
    "Peare UPX fixture data: static recovery must preserve this payload. "
    "Peare UPX fixture data: static recovery must preserve this payload. "
    "Peare UPX fixture data: static recovery must preserve this payload. "
    "Peare UPX fixture data: static recovery must preserve this payload. "
    "Peare UPX fixture data: static recovery must preserve this payload. "
    "Peare UPX fixture data: static recovery must preserve this payload. "
    "Peare UPX fixture data: static recovery must preserve this payload. ";

static unsigned branchy(unsigned value)
{
    switch (value & 7u) {
    case 0: return value + 11u;
    case 1: return value ^ 0x13579bdfu;
    case 2: return value * 3u;
    case 3: return value - 17u;
    case 4: return value | 0x2468ace0u;
    case 5: return value / 3u;
    case 6: return value << 5;
    default: return value >> 2;
    }
}

int main(void)
{
    volatile unsigned result = 0;
    size_t i;
    for (i = 0; i < sizeof(payload); ++i)
        result += branchy((unsigned char) payload[i]);
    return (int) (result & 0x7fu);
}
