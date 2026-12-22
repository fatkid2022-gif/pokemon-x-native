// Pokémon X's shiny check succeeds on one of 4096 equally likely PIDs.
// The game leaves its loop on success. At each failure, retry on 4096-N
// of 4095 equally likely draws and stop on the other N-1. Thus the odds
// of success vs. stopping are 1 : (N-1), without rounding a roll count.
#ifndef RUNTIME_SHINY_H
#define RUNTIME_SHINY_H

#include <cstdint>

namespace runtime::shiny {

constexpr uint32_t base = 4096;
constexpr uint32_t outcomes = base - 1;
// Bound incompatible mods that never accept any PID, even at 1 in 1.
// On the original eligible loop the probability of reaching this is < 2e-28.
constexpr uint32_t limit = 64 * base;

constexpr bool retry(uint32_t denominator, uint32_t attempt, uint32_t draw) {
    return denominator >= 1 && denominator <= base && attempt < limit && draw < base - denominator;
}

} // namespace runtime::shiny
#endif
