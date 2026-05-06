#ifndef BACKTEST_PORTFOLIO_H
#define BACKTEST_PORTFOLIO_H

#include <stddef.h>
#include "strategy.h"
#include "universe.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct Trade {
    char symbol[16];
    char entry_ts[20];
    char exit_ts[20];
    double entry_px;
    double exit_px;
    double qty;
    double pnl;
    double pnl_pct;
} Trade;

typedef struct EquityPoint {
    char ts[20];
    double equity;
    double close_ref;
} EquityPoint;

typedef struct BacktestResult {
    double initial_cash;
    double final_cash;
    double gross_pnl;

    int entries;
    int exits;
    int wins;

    Trade* trades;
    size_t trades_count;
    size_t trades_cap;

    EquityPoint* equity;
    size_t equity_count;
    size_t equity_cap;
} BacktestResult;

int backtest_result_init(BacktestResult* r);

void backtest_result_free(BacktestResult* r);

int backtest_portfolio_run(const Universe* u, const Strategy* s, BacktestResult* out);

#ifdef __cplusplus
}
#endif

#endif //BACKTEST_PORTFOLIO_H