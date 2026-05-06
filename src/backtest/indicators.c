#include "indicators.h"

#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <math.h>

static void set_init(IndicatorSet* s) {
    memset(s, 0, sizeof(*s));
}

void indicators_free(IndicatorSet* set) {
    if (!set) return;
    for (int i = 0; i < set->count; i++) {
        free(set->series[i].values);
        set->series[i].values = NULL;
        set->series[i].key[0] = '\0';
    }

    set->count = 0;
    set->n = 0;
}

double* indicators_get(const IndicatorSet* set, const char* key) {
    if (!set || !key) return NULL;
    for (int i = 0; i < set->count; i++) {
        if (strcmp(set->series[i].key, key) == 0) return set->series[i].values;
    }
    return NULL;
}

static void compute_sma(const double* close, size_t n, int period, double* out) {
    double sum = 0.0;

    for (size_t i = 0; i < n; i++) {
        sum += close[i];
        if((int)i >= period) sum -= close[i - (size_t)period];
        if ((int)i >= period - 1) out[i] = sum / (double)period;
        else out[i] = NAN;
    }
}

//RSI(Wilder smoothing)
static void compute_rsi(const double* close, size_t n, int period, double* out) {
    //Default NAN
    for (size_t i = 0; i < n; i++) out[i] = NAN;
    if (n < (size_t)(period + 1)) return;

    double avg_gain = 0.0, avg_loss = 0.0;

    //Initial averages over first "period" changes
    for (int i = 1; i <= period; i++) {
        double ch = close[i] - close[i - 1];
        if (ch >= 0) avg_gain += ch;
        else avg_loss += -ch;
    }

    avg_gain /= (double)period;
    avg_loss /= (double)period;

    double rs = (avg_loss == 0.0) ? INFINITY : (avg_gain / avg_loss);
    out[period] = 100.0 - (100.0 / (1.0 + rs));

    for (size_t i = (size_t)period + 1; i < n; i++) {
        double ch = close[i] - close[i - 1];
        double gain = (ch > 0) ? ch : 0.0;
        double loss = (ch < 0) ? -ch : 0.0;

        avg_gain = (avg_gain * (period - 1) + gain) / (double)period;
        avg_loss = (avg_loss * (period - 1) + loss) / (double)period;

        rs = (avg_loss == 0.0) ? INFINITY : (avg_gain / avg_loss);
        out[i] = 100.0 - (100.0 / (1.0 + rs));
    }
} 

int indicators_build(const BarArray* bars, const Strategy* strat, IndicatorSet* out) {
    if (!bars || !strat || !out) return 1;
    if (bars->size == 0) return 1;

    set_init(out);
    out->n = bars->size;
    out->count = strat->indicator_count;

    //Build close array
    double* close = (double*)malloc(sizeof(double) * bars->size);
    if (!close) return 1;
    for (size_t i = 0; i < bars->size; i++) close[i] = bars->data[i].close;

    //Allocate + compute each indicator
    for (int k = 0; k < strat->indicator_count; k++) {
        const IndicatorSpec* spec = &strat->indicators[k];
        IndicatorSeries* ser = &out->series[k];

        memset(ser, 0, sizeof(*ser));
        //Copy key safely
        size_t m = sizeof(ser->key) - 1;
        strncpy(ser->key, spec->key, m);
        ser->key[m] = '\0';

        ser->values = (double*)malloc(sizeof(double) * bars->size);
        if (!ser->values) {
            free(close);
            indicators_free(out);
            return 1;
        }

        if (spec->type == IND_SMA) {
            compute_sma(close, bars->size, spec->period, ser->values);
        } else if (spec->type == IND_RSI) {
            compute_rsi(close, bars->size, spec->period, ser->values);
        } else {
            //Should not happen due to validation
            for (size_t i = 0; i < bars->size; i++) ser->values[i] = NAN;
        }
    }

    free(close);
    return 0;
}