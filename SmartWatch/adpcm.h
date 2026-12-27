// IMA-ADPCM, 4 Bit pro Messwert: macht die Aufnahme für Bluetooth viermal kleiner. Gegenstück: Adpcm.kt in der Handy-App.
#pragma once
#include <stdint.h>
#include <stddef.h>

namespace adpcm {
static const int16_t STEPS[89] = {
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143,
    157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552,
    1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487,
    12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767 };

struct State { int value = 0, index = 0; };

inline uint8_t encode(State &s, int sample)
{
    int step = STEPS[s.index], diff = sample - s.value, change = step >> 3;
    uint8_t code = 0;
    if (diff < 0) { code = 8; diff = -diff; }
    if (diff >= step) { code |= 4; diff -= step; change += step; }
    if (diff >= step >> 1) { code |= 2; diff -= step >> 1; change += step >> 1; }
    if (diff >= step >> 2) { code |= 1; change += step >> 2; }
    s.value += code & 8 ? -change : change;
    if (s.value > 32767) s.value = 32767;
    if (s.value < -32768) s.value = -32768;
    s.index += code & 4 ? 2 * (code & 3) + 2 : -1;
    if (s.index < 0) s.index = 0;
    if (s.index > 88) s.index = 88;
    return code;
}
// Schreibt nach out, das auch der Anfang von pcm sein darf. Liefert die Anzahl Bytes
inline size_t encodeAll(const int16_t *pcm, size_t samples, uint8_t *out)
{
    State s;
    size_t n = 0;
    for (size_t i = 0; i + 1 < samples; i += 2) {
        int a = pcm[i], b = pcm[i + 1];
        uint8_t low = encode(s, a);
        out[n++] = low | encode(s, b) << 4;
    }
    return n;
}
}  // namespace adpcm
