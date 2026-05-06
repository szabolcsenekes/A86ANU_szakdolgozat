#include "common.h"

#include <stdlib.h>

int bars_push(BarArray *a, const Bar *b)
{
    if (a->size == a->capacity)
    {
        size_t newcap = (a->capacity == 0) ? 4096 : a->capacity * 2;
        Bar *nd = (Bar *)realloc(a->data, newcap * sizeof(Bar));
        if (!nd)
            return 1;
        a->data = nd;
        a->capacity = newcap;
    }
    a->data[a->size++] = *b;
    return 0;
}

void bars_init(BarArray *a)
{
    a->data = NULL;
    a->size = 0;
    a->capacity = 0;
}

void bars_free(BarArray *bars)
{
    if (!bars)
        return;
    free(bars->data);
    bars->data = NULL;
    bars->size = 0;
    bars->capacity = 0;
}