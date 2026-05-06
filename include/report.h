#ifndef REPORT_H
#define REPORT_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif


typedef struct BacktestResult BacktestResult;

int report_ensure_dir(const char* out_dir);

int report_write_trades_csv(const char* out_dir, const BacktestResult* r);

int report_write_equity_csv(const char* out_dir, const BacktestResult* r);

int report_write_summary_json(const char* out_dir, const BacktestResult* r);

void report_free_result(BacktestResult* r);

#ifdef __cplusplus
}
#endif

#endif //REPORT_H