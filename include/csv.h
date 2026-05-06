#ifndef CSV_H
#define CSV_H

#include "common.h"

#ifdef __cplusplus
extern "C" {
#endif

//Loads OHLCV CSV into out_bars. Returns 0 on succes, non-zero on error
//Expected header (exact columns, in order):
//time,open,high,low,close
int csv_load_ohlcv(const char* filepath, BarArray* out_bars);

//Combined CSV: time,symbol,open,high,low,close
int csv_load_ohlcv_combined(const char* path, BarArray* out);

int csv_is_combined_file(const char* path, int* out_is_combined);

#ifdef __cplusplus
}
#endif

#endif //CSV_H