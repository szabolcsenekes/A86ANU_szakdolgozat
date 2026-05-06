#ifndef GA_CONFIG_H
#define GA_CONFIG_H

#ifdef __cplusplus
extern "C" {
#endif

typedef struct GAIntRange {
    int min, max;
} GAIntRange;

typedef struct GAFloatRange {
    double min, max;
    double step; //0 -> continuous
} GAFloatRange;

typedef struct GAConfig {
    //top-level
    char data[512];
    char out_root[512];
    char strategy_template[512];

    int population;
    int generations;
    int elite_keep;
    int tournament_k;
    double mutation_rate;
    double crossover_rate;
    unsigned long long random_seed;

    //constraints
    char timeframe[16];
    char side[32];
    int max_positions;
    char position_size_mode[32];
    double max_symbol_exposure_pct;
    double min_trade_cash;

    //search space (genes)
    GAIntRange fast_period;
    GAIntRange slow_period;
    GAFloatRange stop_loss_pct;
    GAFloatRange take_profit_pct;
    GAIntRange cooldown_bars;
    GAIntRange max_entries_per_day;
    GAIntRange max_positions_range;
    GAIntRange rsi_period;
    GAFloatRange max_symbol_exposure_pct_range;
    GAFloatRange min_trade_cash_range;

    //rules
    int force_fast_lt_slow;

    //fitness weighted
    double w_final_cash;
    double w_gross_pnl;
    double w_max_drawdown;
    double w_trades;

    int min_trades;
    double min_trades_penalty;
} GAConfig;

int ga_config_load(const char* path, GAConfig* out);

#ifdef __cplusplus
}
#endif

#endif //GA_CONFIG_H