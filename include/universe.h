#ifndef UNIVERSE_H
#define UNIVERSE_H

#include <stddef.h>
#include "common.h"
#include "indicators.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct SymbolSlice {
    char symbol[16];
    BarArray bars;
    IndicatorSet ind;
    int ind_ready;
} SymbolSlice;

typedef struct Universe {
    SymbolSlice* syms;
    size_t count;
} Universe;

int universe_build_from_combined(const BarArray* combined, Universe* out);

SymbolSlice* universe_get(Universe* u, const char* symbol);

int universe_build_indicators(Universe* u, const Strategy* strat);

void universe_free(Universe* u);

#ifdef __cplusplus
}
#endif

#endif //UNIVERSE_H