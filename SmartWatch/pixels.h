// Farben mischen, wie sie im Display liegen: RGB565, höheres Byte zuerst
#pragma once
#include <stdint.h>
static inline uint32_t spread(uint16_t c) { c = c >> 8 | c << 8; return (c | (uint32_t)c << 16) & 0x07E0F81F; }
static inline uint16_t pack(uint32_t c) { c |= c >> 16; return (uint16_t)c >> 8 | (uint16_t)(c << 8); }
static inline uint32_t blend(uint32_t a, uint32_t b, uint32_t part) { return (a + ((b - a) * part >> 5)) & 0x07E0F81F; }     // part: 0 bis 31
