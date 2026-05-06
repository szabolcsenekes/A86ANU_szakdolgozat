#ifndef COMMON_H
#define COMMON_H

#include <stddef.h>

#define TS_LEN 32 //"YYYY-MM-DD HH:MM:SS" + null
#define DAY_LEN 11 //"YYYY-MM-DD" + null

typedef struct Bar {
    long long epoch;
    int day_id;
    char timestamp[TS_LEN]; //"YYYY-MM-DD HH:MM:SS"
    char day[DAY_LEN]; //"YYYY-MM-DD"
    char symbol[16]; //"SPY", "AAPL", ...
    double open, high, low, close, volume;
} Bar;

typedef struct BarArray {
    Bar* data;
    size_t size;
    size_t capacity;
} BarArray;

int bars_push(BarArray *a, const Bar *b);

void bars_init(BarArray *a);

void bars_free(BarArray *bars);

#endif //COMMON_H