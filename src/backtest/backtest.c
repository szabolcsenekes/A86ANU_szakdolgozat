#include "backtest_portfolio.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

// ----- helpers -----

static int is_valid(double x) {
    return !isnan(x) && !isinf(x);
}

static int crosses_above(const double* a, const double* b, size_t i) {
    if (!a || !b || i == 0) return 0;
    double ap = a[i - 1], bp = b[i - 1];
    double an = a[i], bn = b[i];
    if (!is_valid(ap) || !is_valid(bp) || !is_valid(an) || !is_valid(bn)) return 0;
    return (ap <= bp) && (an > bn);
}

static int crosses_below(const double* a, const double* b, size_t i) {
    if (!a || !b || i == 0) return 0;
    double ap = a[i - 1], bp = b[i - 1];
    double an = a[i], bn = b[i];
    if (!is_valid(ap) || !is_valid(bp) || !is_valid(an) || !is_valid(bn)) return 0;
    return (ap >= bp) && (an < bn);
}

static double apply_costs(double price, int side, double fee_bps, double slip_bps) {
    double bps = (fee_bps + slip_bps) / 10000.0;
    return (side > 0) ? price * (1.0 + bps) : price * (1.0 - bps);
}

static int is_last_bar_of_day(const BarArray* bars, size_t i) {
    if (i + 1 >= bars->size) return 1;
    return strcmp(bars->data[i].day, bars->data[i + 1].day) != 0;
}

static int push_equity(BacktestResult* r, const char* ts, double equity, double close) {
    size_t n = r->equity_count;
    EquityPoint* p = (EquityPoint*)realloc(r->equity, (n + 1) * sizeof(EquityPoint));
    if (!p) return 1;
    r->equity = p;
    memset(&r->equity[n], 0, sizeof(EquityPoint));
    snprintf(r->equity[n].ts, sizeof(r->equity[n].ts), "%.19s", ts);
    r->equity[n].equity = equity;
    r->equity[n].close_ref = close;
    r->equity_count++;
    return 0;
}

static int push_trade(BacktestResult* r, const Trade* t) {
    size_t n = r->trades_count;
    Trade* p = (Trade*)realloc(r->trades, (n + 1) * sizeof(Trade));
    if (!p) return 1;
    r->trades = p;
    r->trades[n] = *t;
    r->trades_count++;
    return 0;
}

int backtest_run(const BarArray* bars, const Strategy* s, const IndicatorSet* ind, BacktestResult* out) {
    if (!bars || !s || !ind || !out) return 1;
    memset(out, 0, sizeof(*out));

    const double* fast = indicators_get(ind, "fast");
    const double* slow = indicators_get(ind, "slow");
    if (!fast || !slow) return 2;

    out->initial_cash = s->initial_cash;

    double cash = s->initial_cash;
    double qty = 0.0;
    double entry_px = 0.0;
    char entry_ts[20] = {0};
    int in_pos = 0;

    for (size_t i = 2; i < bars->size; i++)
    {
        double open = bars->data[i].open;
        double close = bars->data[i].close;

        double equity = cash + (in_pos ? qty * close : 0.0);
        if (push_equity(out, bars->data[i].timestamp, equity, close) != 0)
        {
            return 3;
        }

        // --- ENTRY ---
        if (!in_pos && strcmp(s->side, "long_only") == 0)
        {
            if (crosses_above(fast, slow, i - 1))
            {
                double exec = apply_costs(open, +1, s->fee_bps, s->slippage_bps);
                double alloc = cash * (s->position_size_pct / 100.0);
                if (alloc > cash)
                    alloc = cash;
                qty = alloc / exec;
                cash -= qty * exec;
                entry_px = exec;
                snprintf(entry_ts, sizeof(entry_ts), "%.19s", bars->data[i].timestamp);
                in_pos = 1;
                out->entries++;
            }
        }

        // --- EXIT ---
        if (in_pos)
        {
            int exit_signal = 0;
            const char *reason = "";

            if (crosses_below(fast, slow, i - 1))
            {
                exit_signal = 1;
                reason = "cross";
            }

            double chg = (close - entry_px) / entry_px * 100.0;
            if (chg <= -s->stop_loss_pct)
            {
                exit_signal = 1;
                reason = "sl";
            }
            if (chg >= s->take_profit_pct)
            {
                exit_signal = 1;
                reason = "tp";
            }
            if (s->eod_close && is_last_bar_of_day(bars, i))
            {
                exit_signal = 1;
                reason = "eod";
            }

            if (exit_signal)
            {
                double exec_price = (strcmp(reason, "cross") == 0) ? open : close;
                double exec = apply_costs(exec_price, -1, s->fee_bps, s->slippage_bps);

                double pnl = (exec - entry_px) * qty;
                double pnl_pct = (entry_px > 0.0) ? (pnl / (entry_px * qty) * 100) : 0.0;

                cash += qty * exec;
                out->gross_pnl += pnl;
                out->exits++;
                if (pnl > 0) out->wins++;

                Trade t;
                memset(&t, 0, sizeof(t));
                snprintf(t.symbol, sizeof(t.symbol), "%.15s", bars->data[i].symbol);
                snprintf(t.entry_ts, sizeof(t.entry_ts), "%.19s", entry_ts);
                snprintf(t.exit_ts, sizeof(t.exit_ts), "%.19s", bars->data[i].timestamp);
                t.entry_px = entry_px;
                t.exit_px = exec;
                t.qty = qty;
                t.pnl = pnl;
                t.pnl_pct = pnl_pct;

                if (push_trade(out, &t) != 0) return 4;

                qty = 0.0;
                entry_px = 0.0;
                entry_ts[0] = '\0';
                in_pos = 0;
            }
        }
    }

    //final close safety
    if (in_pos && bars->size > 0) {
        size_t i = bars->size - 1;
        double close = bars->data[i].close;
        double exec = apply_costs(close, -1, s->fee_bps, s->slippage_bps);

        double pnl = (exec - entry_px) * qty;
        double pnl_pct = (entry_px > 0.0) ? (pnl / (entry_px * qty) * 100.0) : 0.0;

        cash += qty * exec;
        out->gross_pnl += pnl;
        out->exits++;
        if (pnl > 0) out->wins++;

        Trade t;
        memset(&t, 0, sizeof(t));
        snprintf(t.symbol, sizeof(t.symbol), "%.15s", bars->data[i].symbol);
        snprintf(t.entry_ts, sizeof(t.entry_ts), "%.19s", entry_ts);
        snprintf(t.exit_ts, sizeof(t.exit_ts), "%.19s", bars->data[i].timestamp);
        t.entry_px = entry_px;
        t.exit_px = exec;
        t.qty = qty;
        t.pnl = pnl;
        t.pnl_pct = pnl_pct;

        if (push_trade(out, &t) != 0) return 5;
    }

    out->final_cash = cash;
    return 0;
}