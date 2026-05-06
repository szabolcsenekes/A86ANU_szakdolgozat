#ifndef STRATEGY_H
#define STRATEGY_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum IndicatorType {
    IND_SMA = 0,
    IND_RSI = 1
} IndicatorType;

typedef struct IndicatorSpec {
    char key[16];           //e.g. "fast"
    IndicatorType type;     //SMA/RSI
    int period;             //2..400
} IndicatorSpec;

typedef enum OpType {
    OP_CROSSES_ABOVE = 0,
    OP_CROSSES_BELOW = 1,
    OP_GT = 2,
    OP_LT = 3
} OpType;

typedef struct Condition {
    OpType op;
    char a[16];         //indicator key
    int b_is_number;    //1 -> b_number, 0 -> b_key
    char b_key[16];     //if b_is_number == 0
    double b_number;    //if b_is_number == 1
} Condition;

typedef struct Strategy {
    char name[64];
    char timeframe[8];
    char side[16]; //"long_only"

    //risk
    double initial_cash;
    double position_size_pct; //1..100
    double stop_loss_pct; //percent
    double take_profit_pct; //percent
    double fee_bps;
    double slippage_bps;
    int eod_close; //must be 1 in v1
    // v1.1 portfolio controls(optional)
    int max_positions; //default: 5
    int max_entries_per_day; //default: 0 (0 = unlimited)
    int cooldown_bars; //default: 0

    //indicators
    IndicatorSpec indicators[16];
    int indicator_count;

    //rules
    Condition entry_conds[8];
    int entry_count;
    Condition exit_conds[8];
    int exit_count;

    //v1.2 sizing / exposure (optional)
    char position_size_mode[16]; //"cash_pct" (default) | "equal_weight"
    double max_symbol_exposure_pct; //default: 100.0 (no cap)
    double min_trade_cash; //default: 0.0
} Strategy;

//Loads and validates Strategy JSON(v1). Returns 0 on success
int strategy_load_from_json_file(const char* filephat, Strategy* out);

//Debug print
void strategy_print(const Strategy* s);

//Helpers
int strategy_find_indicator(const Strategy* s, const char* key);

#ifdef __cplusplus
}
#endif

#endif //STRATEGY_H