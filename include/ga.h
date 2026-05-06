#ifndef GA_H
#define GA_H

#include "ga_config.h"
#include "strategy.h"
#include "universe.h"
#include "backtest_portfolio.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct GAIndividual {
    int fast_period;
    int slow_period;
    double stop_loss_pct;
    double take_profit_pct;
    int cooldown_bars;
    int max_entries_per_day;
    int max_positions;
    double max_symbol_exposure_pct;
    double min_trade_cash;

    int rsi_period;

    double fitness;

    //diagnostics (best of gen)
    double final_cash;
    double max_drawdown;
    int trades;

    int entry_rsi;
    int exit_rsi;
} GAIndividual;

typedef struct GAState {
    GAIndividual* pop;
    GAIndividual* next;
    int n;

    unsigned long long rng;
} GAState;

int ga_run(const GAConfig* cfg, Universe* u, const Strategy* template_strat, const char* run_dir);

#ifdef __cplusplus
}
#endif

#endif //GA_H