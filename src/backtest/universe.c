#include "universe.h"
#include "common.h"
#include "indicators.h"

#include <stdlib.h>
#include <string.h>
#include <stdio.h>

static int find_symbol_index(SymbolSlice* syms, size_t n, const char* sym) {
    for (size_t i = 0; i < n; i++) {
        if (strcmp(syms[i].symbol, sym) == 0) return (int)i;
    }
    return -1;
}

int universe_build_from_combined(const BarArray* combined, Universe* out) {
    if (!combined || !out) return 1;
    memset(out, 0, sizeof(*out));

    size_t cap = 16;
    SymbolSlice* syms = (SymbolSlice*)calloc(cap, sizeof(SymbolSlice));
    if (!syms) return 2;

    size_t count = 0;

    for (size_t i = 0; i < combined->size; i++) {
        const Bar* b = &combined->data[i];
        if (b->symbol[0] == '\0') continue;

        int idx = find_symbol_index(syms, count, b->symbol);
        if (idx < 0) {
            if (count == cap) {
                cap *= 2;
                SymbolSlice* p = (SymbolSlice*)realloc(syms, cap * sizeof(SymbolSlice));
                if (!p) {
                    for (size_t k = 0; k < count; k++) bars_free(&syms[k].bars);
                    free(syms);
                    return 3;
                }

                syms = p;
                memset(&syms[count], 0, (cap - count) * sizeof(SymbolSlice));
            }

            snprintf(syms[count].symbol, sizeof(syms[count].symbol), "%.15s", b->symbol);
            bars_init(&syms[count].bars);

            syms[count].ind_ready = 0;
            memset(&syms[count].ind, 0, sizeof(IndicatorSet));

            idx = (int)count;
            count++;
        }

        if (bars_push(&syms[idx].bars, b) != 0) {
            for (size_t k = 0; k < count; k++) bars_free(&syms[k].bars);
            free(syms);
            return 4;
        }
    }

    out->syms = syms;
    out->count = count;
    return 0;
}

SymbolSlice* universe_get(Universe* u, const char* symbol) {
    if (!u || !symbol) return NULL;
    for (size_t i = 0; i < u->count; i++) {
        if (strcmp(u->syms[i].symbol, symbol) == 0) return &u->syms[i];
    }
    return NULL;
}

int universe_build_indicators(Universe *u, const Strategy *strat) {
    if (!u || !strat) return 1;

    for (size_t i = 0; i < u->count; i++) {
        SymbolSlice* s = &u->syms[i];

        if (s->ind_ready) {
            indicators_free(&s->ind);
            s->ind_ready = 0;
        }

        if (s->bars.size == 0) continue;

        if (indicators_build(&s->bars, strat, &s->ind) != 0) {
            fprintf(stderr, "ERROR:indicators_build failed for %s (bars=%zu)\n", s->symbol, s->bars.size);
            return 2;
        }
        s->ind_ready = 1;
    }
    return 0;
}

    void universe_free(Universe *u)
{
    if (!u) return;
    for (size_t i = 0; i < u->count; i++) {
        if (u->syms[i].ind_ready) {
            indicators_free(&u->syms[i].ind);
            u->syms[i].ind_ready = 0;
        }
        bars_free(&u->syms[i].bars);
        u->syms[i].symbol[0] = '\0';
    }
    free(u->syms);
    u->syms = NULL;
    u->count = 0;
}