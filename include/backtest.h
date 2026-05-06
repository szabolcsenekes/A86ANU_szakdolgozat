#ifndef BACKTEST_H
#define BACKTEST_H

#include "csv.h"
#include "strategy.h"
#include "indicators.h"
#include "report.h"

#ifdef __cplusplus
extern "C" {
#endif

int backtest_run(const BarArray* bars, const Strategy* strat, const IndicatorSet* ind, BacktestResult* out);

#ifdef __cplusplus
}
#endif

#endif //BACKTEST_H