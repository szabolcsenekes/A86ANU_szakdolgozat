#ifndef INDICATORS_H
#define INDICATORS_H

#include <stddef.h>
#include "common.h"
#include "strategy.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct IndicatorSeries {
    char key[16]; //indicator key from strategy, e.g. "fast"
    double* values; //length = n(bars)
} IndicatorSeries;

typedef struct IndicatorSet {
    IndicatorSeries series[16];
    int count;
    size_t n; //number of bars
} IndicatorSet;

//Compute all indicators defined in Strategy on given bars
//Returns 0 on succes
int indicators_build(const BarArray* bars, const Strategy* strat, IndicatorSet* out);

//Lookup indicator values by key(returns NULL if not found)
double* indicators_get(const IndicatorSet* set, const char* key);

//Free all allocated memory in IndicatorSet
void indicators_free(IndicatorSet* set);

#ifdef __cplusplus
}
#endif

#endif //INDICATORS_H