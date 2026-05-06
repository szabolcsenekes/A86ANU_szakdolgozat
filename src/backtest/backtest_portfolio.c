#include "backtest_portfolio.h"

#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <math.h>

#include "indicators.h"

static int is_valid(double x) {
    return !isnan(x) && !isinf(x);
}

static double get_condition_value(
    const Condition *c,
    const IndicatorSet *ind,
    size_t i,
    int use_b)
{
    if (use_b && c->b_is_number)
    {
        return c->b_number;
    }

    const char *key = use_b ? c->b_key : c->a;
    const double *values = indicators_get(ind, key);

    if (!values)
        return NAN;

    return values[i];
}

static int eval_condition(
    const Condition *c,
    const IndicatorSet *ind,
    size_t i)
{
    if (!c || !ind)
        return 0;

    double a_now = get_condition_value(c, ind, i, 0);
    double b_now = get_condition_value(c, ind, i, 1);

    if (!is_valid(a_now) || !is_valid(b_now))
        return 0;

    if (c->op == OP_GT)
    {
        return a_now > b_now;
    }

    if (c->op == OP_LT)
    {
        return a_now < b_now;
    }

    if (i == 0)
        return 0;

    double a_prev;
    double b_prev;

    const double *a_series = indicators_get(ind, c->a);
    if (!a_series)
        return 0;

    a_prev = a_series[i - 1];

    if (c->b_is_number)
    {
        b_prev = c->b_number;
    }
    else
    {
        const double *b_series = indicators_get(ind, c->b_key);
        if (!b_series)
            return 0;
        b_prev = b_series[i - 1];
    }

    if (!is_valid(a_prev) || !is_valid(b_prev))
        return 0;

    if (c->op == OP_CROSSES_ABOVE)
    {
        return a_prev <= b_prev && a_now > b_now;
    }

    if (c->op == OP_CROSSES_BELOW)
    {
        return a_prev >= b_prev && a_now < b_now;
    }

    return 0;
}

static double apply_costs(double price, int side, double fee_bps, double slip_bps) {
    double bps = (fee_bps + slip_bps) / 10000.0;
    return (side > 0) ? price * (1.0 + bps) : price * (1.0 - bps);
}

static void ts19(char dst[20], const char* src) {
    snprintf(dst, 20, "%.19s", src ? src : "");
}

static int is_last_bar_of_day(const BarArray* bars, size_t i) {
    if (i + 1 >= bars->size) return 1;
    return strcmp(bars->data[i].day, bars->data[i + 1].day) != 0;
}

int backtest_result_init(BacktestResult* r) {
    if (!r) return 1;
    memset(r, 0, sizeof(*r));
    return 0;
}

void backtest_result_free(BacktestResult* r) {
    if (!r) return;
    free(r->trades);
    free(r->equity);
    memset(r, 0, sizeof(*r));
}

static int push_trade(BacktestResult* r, const Trade* t) {
    if (r->trades_count + 1 > r->trades_cap) {
        size_t nc = (r->trades_cap == 0) ? 256 : r->trades_cap * 2;
        Trade* p = (Trade*)realloc(r->trades, nc * sizeof(Trade));
        if (!p) return 1;
        r->trades = p;
        r->trades_cap = nc;
    }
    r->trades[r->trades_count++] = *t;
    return 0;
}

static int push_equity(BacktestResult* r, const char* ts, double eq, double close_ref) {
    if (r->equity_count + 1 > r->equity_cap) {
        size_t nc = (r->equity_cap == 0) ? 1024 : r->equity_cap * 2;
        EquityPoint *p = (EquityPoint*)realloc(r->equity, nc * sizeof(EquityPoint));
        if (!p) return 1;
        r->equity = p;
        r->equity_cap = nc;
    }
    size_t n = r->equity_count++;
    ts19(r->equity[n].ts, ts);
    r->equity[n].equity = eq;
    r->equity[n].close_ref = close_ref;
    return 0;
}

typedef struct Position {
    int active;
    char symbol[16];
    double qty;
    double entry_px;
    char entry_ts[20];
    const SymbolSlice* ss;
} Position;

typedef struct SymCtx {
    const SymbolSlice* ss;
    const double* fast;
    const double* slow;
    double last_close;
    int has_last;
    size_t last_entry_i;
    int has_last_entry;
    char cur_day[11];
    int entries_today;
} SymCtx;

static int find_symctx(SymCtx* ctx, size_t n, const char* sym) {
    for (size_t i = 0; i < n; i++) {
        if (strcmp(ctx[i].ss->symbol, sym) == 0) return (int)i;
    }
    return -1;
}

static int find_pos(Position* pos, int maxp, const char* sym) {
    for (int i = 0; i < maxp; i++) {
        if (pos[i].active && strcmp(pos[i].symbol, sym) == 0) return i;
    }
    return -1;
}

static int free_pos_slot(Position* pos, int maxp) {
    for (int i = 0; i < maxp; i++) if (!pos[i].active) return i;
    return -1;
}

static double portfolio_equity(double cash, SymCtx* ctx, size_t nctx, Position* pos, int maxp) {
    double eq = cash;
    for (int i = 0; i < maxp; i++) {
        if (!pos[i].active) continue;
        int k = find_symctx(ctx, nctx, pos[i].symbol);
        if (k >= 0 && ctx[k].has_last) eq += pos[i].qty * ctx[k].last_close;
    }
    return eq;
}

static int next_timestamp(const Universe *u, SymCtx *ctx, size_t *idx, long long *out_ts, char out_ts_str[20])
{
    int found = 0;
    long long best = 9223372036854775807LL;
    const char *best_str = NULL;

    for (size_t si = 0; si < u->count; si++)
    {
        const BarArray *bars = &ctx[si].ss->bars;
        size_t i = idx[si];
        if (i >= bars->size)
            continue;

        long long ts = bars->data[i].epoch;
        if (!found || ts < best)
        {
            found = 1;
            best = ts;
            best_str = bars->data[i].timestamp;
        }
    }

    if (!found)
        return 0;

    *out_ts = best;
    if (out_ts_str && best_str)
    {
        snprintf(out_ts_str, 20, "%.19s", best_str);
    }
    return 1;
}

static double symbol_value(const SymCtx* c, const Position* pos, int maxp) {
    for (int i = 0; i < maxp; i++) {
        if (!pos[i].active) continue;
        if (strcmp(pos[i].symbol, c->ss->symbol) == 0) {
            if (c->has_last) return pos[i].qty * c->last_close;
            return 0.0;
        }
    }
    return 0.0;
}

int backtest_portfolio_run(const Universe *u, const Strategy *s, BacktestResult *out)
{
    if (!u || !s || !out)
        return 1;
    if (u->count == 0)
        return 2;

    out->initial_cash = s->initial_cash;

    SymCtx *ctx = (SymCtx *)calloc(u->count, sizeof(SymCtx));
    if (!ctx)
        return 3;

    char cur_day[11] = "";
    int entries_today = 0;

    for (size_t i = 0; i < u->count; i++)
    {
        const SymbolSlice *ss = &u->syms[i];
        ctx[i].ss = ss;
        ctx[i].fast = indicators_get(&ss->ind, "fast");
        ctx[i].slow = indicators_get(&ss->ind, "slow");
        ctx[i].has_last = 0;
        ctx[i].last_close = 0.0;
        ctx[i].has_last_entry = 0;
        ctx[i].last_entry_i = 0;
        ctx[i].cur_day[0] = '\0';
        ctx[i].entries_today = 0;

        if (!ss->ind_ready)
        {
            fprintf(stderr, "ERROR: indicators not ready for %s\n", ss->symbol);
            free(ctx);
            return 4;
        }
    }

    int MAX_POS = (s->max_positions > 0) ? s->max_positions : 5;
    if (MAX_POS > 50)
        MAX_POS = 50;
    Position *pos = (Position *)calloc(MAX_POS, sizeof(Position));
    if (!pos)
    {
        free(ctx);
        return 5;
    }

    size_t *idx = (size_t *)calloc(u->count, sizeof(size_t));
    if (!idx)
    {
        free(pos);
        free(ctx);
        return 6;
    }

    double cash = s->initial_cash;

    int entries = 0, exits = 0, wins = 0;
    double gross_pnl = 0.0;

    long long current_ts;
    char current_ts_str[20];

    while (next_timestamp(u, ctx, idx, &current_ts, current_ts_str))
    {
        int processed_any = 0;

        for (size_t si = 0; si < u->count; si++)
        {
            SymCtx *c = &ctx[si];
            const BarArray *bars = &c->ss->bars;
            size_t i = idx[si];

            if (i >= bars->size)
                continue;
            if (bars->data[i].epoch != current_ts)
                continue;

            processed_any = 1;

            // Védelem az i-1 alulcsordulása ellen
            if (i == 0)
            {
                idx[si]++;
                continue;
            }

            double close = bars->data[i].close;
            double open = bars->data[i].open;
            c->last_close = close;
            c->has_last = 1;

            if (strcmp(cur_day, bars->data[i].day) != 0)
            {
                snprintf(cur_day, sizeof(cur_day), "%.10s", bars->data[i].day);
                entries_today = 0;
            }

            // --- KILÉPÉS (EXIT) ---
            int pidx = find_pos(pos, MAX_POS, c->ss->symbol);
            if (pidx >= 0)
            {
                int exit_signal = 0;
                int use_open_px = 0;

                for (int ei = 0; ei < s->exit_count; ei++)
                {
                    // A kilépést is a lezárt (i - 1) gyertyán vizsgáljuk
                    if (eval_condition(&s->exit_conds[ei], &c->ss->ind, i - 1))
                    {
                        exit_signal = 1;
                        use_open_px = 1;
                        break;
                    }
                }

                double entry_px = pos[pidx].entry_px;
                double chg = (close - entry_px) / entry_px * 100.0;
                if (chg <= -s->stop_loss_pct)
                    exit_signal = 1;
                if (chg >= s->take_profit_pct)
                    exit_signal = 1;

                if (s->eod_close && is_last_bar_of_day(bars, i))
                {
                    exit_signal = 1;
                    use_open_px = 0; // EOD zárás a záróáron történik
                }

                if (exit_signal)
                {
                    double exec_px = use_open_px ? open : close;
                    double exec = apply_costs(exec_px, -1, s->fee_bps, s->slippage_bps);

                    double pnl = (exec - pos[pidx].entry_px) * pos[pidx].qty;
                    cash += pos[pidx].qty * exec;
                    gross_pnl += pnl;
                    exits++;
                    if (pnl > 0)
                        wins++;

                    Trade t;
                    memset(&t, 0, sizeof(t));
                    snprintf(t.symbol, sizeof(t.symbol), "%s", pos[pidx].symbol);
                    ts19(t.entry_ts, pos[pidx].entry_ts);
                    ts19(t.exit_ts, bars->data[i].timestamp);
                    t.entry_px = pos[pidx].entry_px;
                    t.exit_px = exec;
                    t.qty = pos[pidx].qty;
                    t.pnl = pnl;
                    double denom = pos[pidx].entry_px * pos[pidx].qty;
                    t.pnl_pct = (denom != 0.0) ? (pnl / denom) * 100.0 : 0.0;
                    (void)push_trade(out, &t);

                    pos[pidx].active = 0;
                    pos[pidx].qty = 0.0;
                    pos[pidx].entry_px = 0.0;
                    pos[pidx].entry_ts[0] = '\0';
                    pos[pidx].symbol[0] = '\0';
                    pos[pidx].ss = NULL;
                }
            }

            // entry limit
            if (s->max_entries_per_day > 0 && entries_today >= s->max_entries_per_day)
            {
                idx[si]++;
                continue;
            }

            // cooldown
            if (s->cooldown_bars > 0 && c->has_last_entry)
            {
                if (i < c->last_entry_i + (size_t)s->cooldown_bars)
                {
                    idx[si]++;
                    continue;
                }
            }

            // --- BELÉPÉS (ENTRY) ---
            if (find_pos(pos, MAX_POS, c->ss->symbol) < 0)
            {
                if (strcmp(s->side, "long_only") == 0)
                {
                    int entry_signal = 1;

                    // Ellenőrizzük az összes belépési feltételt
                    for (int ei = 0; ei < s->entry_count; ei++)
                    {
                        if (!eval_condition(&s->entry_conds[ei], &c->ss->ind, i - 1))
                        {
                            entry_signal = 0;
                            break;
                        }
                    }

                    if (entry_signal)
                    {
                        int can_enter = 1;
                        double eq_now = portfolio_equity(cash, ctx, u->count, pos, MAX_POS);

                        double alloc = 0.0;
                        if (strcmp(s->position_size_mode, "equal_weight") == 0)
                        {
                            alloc = (MAX_POS > 0) ? (eq_now / (double)MAX_POS) : 0.0;
                        }
                        else
                        {
                            alloc = cash * (s->position_size_pct / 100.0);
                        }

                        double cap_value = eq_now * (s->max_symbol_exposure_pct / 100.0);
                        double cur_sym_val = symbol_value(c, pos, MAX_POS);

                        if (cur_sym_val >= cap_value)
                        {
                            can_enter = 0;
                        }
                        else
                        {
                            double room = cap_value - cur_sym_val;
                            if (alloc > room)
                                alloc = room;
                        }

                        if (alloc > cash)
                            alloc = cash;
                        if (alloc < s->min_trade_cash)
                            can_enter = 0;

                        if (can_enter)
                        {
                            int slot = free_pos_slot(pos, MAX_POS);
                            if (slot >= 0)
                            {
                                // A kötést a nyitóáron hajtjuk végre!
                                double exec = apply_costs(open, +1, s->fee_bps, s->slippage_bps);
                                if (exec > 0.0 && alloc > 0.0)
                                {
                                    double qty = alloc / exec;

                                    cash -= qty * exec;

                                    pos[slot].active = 1;
                                    snprintf(pos[slot].symbol, sizeof(pos[slot].symbol), "%s", c->ss->symbol);
                                    pos[slot].qty = qty;
                                    pos[slot].entry_px = exec;
                                    ts19(pos[slot].entry_ts, bars->data[i].timestamp);
                                    pos[slot].ss = c->ss;

                                    entries++;
                                    entries_today++;
                                    c->has_last_entry = 1;
                                    c->last_entry_i = i;
                                }
                            }
                        }
                    }
                }
            }

            idx[si]++;
        }

        if (processed_any)
        {
            double eq = portfolio_equity(cash, ctx, u->count, pos, MAX_POS);

            double close_ref = 0.0;
            for (size_t si2 = 0; si2 < u->count; si2++)
            {
                if (ctx[si2].has_last)
                {
                    close_ref = ctx[si2].last_close;
                    break;
                }
            }

            (void)push_equity(out, current_ts_str, eq, close_ref);
        }
    }

    // NAP VÉGI / FINAL ZÁRÁSOK
    for (int pidx = 0; pidx < MAX_POS; pidx++)
    {
        if (!pos[pidx].active)
            continue;
        int k = find_symctx(ctx, u->count, pos[pidx].symbol);
        if (k < 0 || !ctx[k].has_last)
            continue;

        double close = ctx[k].last_close;
        double exec = apply_costs(close, -1, s->fee_bps, s->slippage_bps);
        double pnl = (exec - pos[pidx].entry_px) * pos[pidx].qty;
        cash += pos[pidx].qty * exec;
        gross_pnl += pnl;
        exits++;
        if (pnl > 0)
            wins++;

        Trade t;
        memset(&t, 0, sizeof(t));
        snprintf(t.symbol, sizeof(t.symbol), "%.15s", pos[pidx].symbol);
        ts19(t.entry_ts, pos[pidx].entry_ts);
        ts19(t.exit_ts, "FINAL");
        t.entry_px = pos[pidx].entry_px;
        t.exit_px = exec;
        t.qty = pos[pidx].qty;
        t.pnl = pnl;

        double denom = pos[pidx].entry_px * pos[pidx].qty;
        t.pnl_pct = (denom != 0) ? (pnl / denom) * 100.0 : 0.0;
        (void)push_trade(out, &t);

        pos[pidx].active = 0;
    }

    out->final_cash = cash;
    out->gross_pnl = gross_pnl;
    out->entries = entries;
    out->exits = exits;
    out->wins = wins;

    free(pos);
    free(idx);
    free(ctx);
    return 0;
}