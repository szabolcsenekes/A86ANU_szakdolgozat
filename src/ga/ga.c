#include "ga.h"
#include "report.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <math.h>

static unsigned long long xorshift64star(unsigned long long* s) {
    unsigned long long x = *s;
    x ^= x >> 12;
    x ^= x << 25;
    x ^= x >> 27;
    *s = x;
    return x * 2685821657736338717ULL;
}

static double rnd01(unsigned long long* s) {
    //[0,1)
    unsigned long long x = xorshift64star(s);
    //take top 53 bits;
    const unsigned long long m = (1ULL << 53) - 1;
    return (double)(x & m) / (double)(m + 1ULL);
}

static int rnd_int(unsigned long long* s, int lo, int hi) {
    if (hi < lo) {
        int t = lo;
        lo = hi;
        hi = t;
    }
    int span = hi - lo + 1;
    int v = (int)(rnd01(s) * (double)span);
    if (v < 0) v = 0;
    if (v >= span) v = span - 1;
    return lo + v;
}

static double clampd(double x, double lo, double hi) {
    if (x < lo) return lo;
    if (x > hi) return hi;
    return x;
}

static int clampi(int x, int lo, int hi) {
    if (x < lo) return lo;
    if (x > hi) return hi;
    return x;
}

static double round_step(double x, double step) {
    if (step <= 0.0) return x;
    return floor((x / step) + 0.5) * step;
}

static double max_drawdown_from_equity(const BacktestResult* r) {
    if (!r || r->equity_count == 0) return 0.0;
    double peak = r->equity[0].equity;
    if (peak <= 0.0) peak = 1.0;
    double maxdd = 0.0;
    for (size_t i = 0; i < r->equity_count; i++) {
        double eq = r->equity[i].equity;
        if (eq > peak) peak = eq;
        if (peak > 0.0) {
            double dd = (peak - eq) / peak; //0..1
            if (dd > maxdd) maxdd = dd;
        }
    }

    return maxdd;
}

static void repair_rules(const  GAConfig* cfg, GAIndividual* ind) {
    if (!cfg->force_fast_lt_slow) return;
    if (ind->fast_period >= ind->slow_period) {
        //simplest repair: push slow up if possible, else pull fast down
        if (ind->slow_period < cfg->slow_period.max) {
            ind->slow_period = clampi(ind->fast_period + 1, cfg->slow_period.min, cfg->slow_period.max);
        } else {
            ind->fast_period = clampi(ind->slow_period - 1, cfg->fast_period.min, cfg->fast_period.max);
        }
        if (ind->fast_period >= ind->slow_period) {
            //last resort: swap
            int t = ind->fast_period;
            ind->fast_period = ind->slow_period;
            ind->slow_period = t;
            if (ind->fast_period >= ind->slow_period) {
                ind->fast_period = clampi(cfg->fast_period.min, cfg->fast_period.min, cfg->fast_period.max);
                ind->slow_period = clampi(cfg->slow_period.max, cfg->slow_period.min, cfg->slow_period.max);
            }
        }
    }
}

static void random_individual(const GAConfig* cfg, unsigned long long* rng, GAIndividual* out) {
    memset(out, 0, sizeof(*out));
    out->fast_period = rnd_int(rng, cfg->fast_period.min, cfg->fast_period.max);
    out->slow_period = rnd_int(rng, cfg->slow_period.min, cfg->slow_period.max);

    out->stop_loss_pct = cfg->stop_loss_pct.min + rnd01(rng) * (cfg->stop_loss_pct.max - cfg->stop_loss_pct.min);
    out->stop_loss_pct = round_step(out->stop_loss_pct, cfg->stop_loss_pct.step);
    out->stop_loss_pct = clampd(out->stop_loss_pct, cfg->stop_loss_pct.min, cfg->stop_loss_pct.max);

    out->take_profit_pct = cfg->take_profit_pct.min + rnd01(rng) * (cfg->take_profit_pct.max - cfg->take_profit_pct.min);
    out->take_profit_pct = round_step(out->take_profit_pct, cfg->take_profit_pct.step);
    out->take_profit_pct = clampd(out->take_profit_pct, cfg->take_profit_pct.min, cfg->take_profit_pct.max);

    out->cooldown_bars = rnd_int(rng, cfg->cooldown_bars.min, cfg->cooldown_bars.max);
    out->max_entries_per_day = rnd_int(rng, cfg->max_entries_per_day.min, cfg->max_entries_per_day.max);

    out->rsi_period = rnd_int(rng, cfg->rsi_period.min, cfg->rsi_period.max);

    out->entry_rsi = rnd_int(rng, 20, 40);
    out->exit_rsi = rnd_int(rng, 50, 75);

    out->max_positions = rnd_int(rng,
                                 cfg->max_positions_range.min,
                                 cfg->max_positions_range.max);

    out->max_symbol_exposure_pct =
        cfg->max_symbol_exposure_pct_range.min +
        rnd01(rng) * (cfg->max_symbol_exposure_pct_range.max - cfg->max_symbol_exposure_pct_range.min);
    out->max_symbol_exposure_pct =
        round_step(out->max_symbol_exposure_pct, cfg->max_symbol_exposure_pct_range.step);
    out->max_symbol_exposure_pct =
        clampd(out->max_symbol_exposure_pct,
               cfg->max_symbol_exposure_pct_range.min,
               cfg->max_symbol_exposure_pct_range.max);

    out->min_trade_cash =
        cfg->min_trade_cash_range.min +
        rnd01(rng) * (cfg->min_trade_cash_range.max - cfg->min_trade_cash_range.min);
    out->min_trade_cash =
        round_step(out->min_trade_cash, cfg->min_trade_cash_range.step);
    out->min_trade_cash =
        clampd(out->min_trade_cash,
               cfg->min_trade_cash_range.min,
               cfg->min_trade_cash_range.max);

    repair_rules(cfg, out);
}

static int find_indicator_idx(const Strategy* s, const char* key) {
    for (int i = 0; i < s->indicator_count; i++) {
        if (strcmp(s->indicators[i].key, key) == 0) return i;
    }
    return -1;
}

static void safe_copy(char* dst, size_t dstsz, const char* src) {
    if (!dst || dstsz == 0) return;
    if (!src) {
        dst[0] = '\0';
        return;
    }
    strncpy(dst, src, dstsz - 1);
    dst[dstsz - 1] = '\0';
}

static void apply_constraints(const GAConfig* cfg, Strategy* s) {
    safe_copy(s->timeframe, sizeof(s->timeframe), cfg->timeframe);
    safe_copy(s->side, sizeof(s->side), cfg->side);
    s->max_positions = cfg->max_positions;
    safe_copy(s->position_size_mode, sizeof(s->position_size_mode), cfg->position_size_mode);
    s->max_symbol_exposure_pct = cfg->max_symbol_exposure_pct;
    s->min_trade_cash = cfg->min_trade_cash;
}

static int apply_individual_to_strategy(const GAConfig* cfg, const GAIndividual* ind, Strategy* s) {
    apply_constraints(cfg, s);

    //indicators: expect keys "fast" and "slow" in template strategy
    int fi = find_indicator_idx(s, "fast");
    int si = find_indicator_idx(s, "slow");
    int ri = find_indicator_idx(s, "rsi");
    if (fi >= 0)
    {
        s->indicators[fi].period = ind->fast_period;
    }

    if (si >= 0)
    {
        s->indicators[si].period = ind->slow_period;
    }

    if (ri >= 0)
    {
        s->indicators[ri].period = ind->rsi_period;
    }

    //risk genes
    s->stop_loss_pct = ind->stop_loss_pct;
    s->take_profit_pct = ind->take_profit_pct;
    s->cooldown_bars = ind->cooldown_bars;
    s->max_entries_per_day = ind->max_entries_per_day;
    s->max_positions = ind->max_positions;
    s->max_symbol_exposure_pct = ind->max_symbol_exposure_pct;
    s->min_trade_cash = ind->min_trade_cash;
    if (s->entry_count > 0)
    {
        s->entry_conds[0].b_number = (double)ind->entry_rsi;
        s->entry_conds[0].b_is_number = 1;
    }

    if (s->exit_count > 0)
    {
        s->exit_conds[0].b_number = (double)ind->exit_rsi;
        s->exit_conds[0].b_is_number = 1;
    }

    return 0;
}

static double compute_fitness(const GAConfig *cfg, const BacktestResult *r, double maxdd)
{
    if (!cfg || !r)
        return -1e300;

    double initial = r->initial_cash;
    if (initial <= 0.0)
        initial = 1.0;

    // normalized metrics
    double final_return = (r->final_cash - r->initial_cash) / initial;
    double gross_return = r->gross_pnl / initial;
    double drawdown_penalty = maxdd; // 0..1
    double trades_penalty = (double)r->trades_count / 100.0;

    double fitness = 0.0;

    fitness += cfg->w_final_cash * final_return;
    fitness += cfg->w_gross_pnl * gross_return;
    fitness += cfg->w_max_drawdown * drawdown_penalty;
    fitness += cfg->w_trades * trades_penalty;

    // minimum trade penalty
    if ((int)r->trades_count < cfg->min_trades)
    {
        double missing = (double)(cfg->min_trades - (int)r->trades_count);
        double ratio = missing / (double)cfg->min_trades; // 0..1
        fitness -= cfg->min_trades_penalty * ratio;
    }

    if (r->final_cash <= initial * 0.25)
    {
        fitness -= 1000.0;
    }

    return fitness;
}

static int eval_individual(const GAConfig* cfg, Universe* u, const Strategy* base, GAIndividual* ind) {
    Strategy s = *base;

    if (apply_individual_to_strategy(cfg, ind, &s) != 0) return 2;

    //indicators must match periods
    if (universe_build_indicators(u, &s) != 0) {
        fprintf(stderr, "GA: universe_build_indicators failed\n");
        return 3;
    }

    BacktestResult r;
    backtest_result_init(&r);

    int rc = backtest_portfolio_run(u, &s, &r);
    if (rc != 0) {
        backtest_result_free(&r);
        return 4;
    }

    double dd = max_drawdown_from_equity(&r);
    ind->final_cash = r.final_cash;
    ind->max_drawdown = dd;
    ind->trades = (int)r.trades_count;
    ind->fitness = compute_fitness(cfg, &r, dd);

    backtest_result_free(&r);
    return 0;
}

static int cmp_fit_desc(const void* a, const void* b) {
    const GAIndividual* x = (const GAIndividual*)a;
    const GAIndividual* y = (const GAIndividual*)b;
    if (x->fitness < y->fitness) return 1;
    if (x->fitness > y->fitness) return -1;
    return 0;
}

static GAIndividual tournament_select(const GAConfig* cfg, unsigned long long* rng, const GAIndividual* pop, int n) {
    int best = rnd_int(rng, 0, n-1);
    for (int i = 1; i < cfg->tournament_k; i++) {
        int j = rnd_int(rng, 0, n - 1);
        if (pop[j].fitness > pop[best].fitness) best = j;
    }
    return pop[best];
}

static void crossover_uniform(unsigned long long* rng, const GAConfig* cfg, const GAIndividual* a, const GAIndividual* b, GAIndividual* c) {
    *c = *a;

    if (rnd01(rng) < 0.5) c->fast_period = b->fast_period;
    if (rnd01(rng) < 0.5) c->slow_period = b->slow_period;
    if (rnd01(rng) < 0.5) c->stop_loss_pct = b->stop_loss_pct;
    if (rnd01(rng) < 0.5) c->take_profit_pct = b->take_profit_pct;
    if (rnd01(rng) < 0.5) c->cooldown_bars = b->cooldown_bars;
    if (rnd01(rng) < 0.5) c->max_entries_per_day = b->max_entries_per_day;
    if (rnd01(rng) < 0.5)
        c->max_positions = b->max_positions;
    if (rnd01(rng) < 0.5)
        c->max_symbol_exposure_pct = b->max_symbol_exposure_pct;
    if (rnd01(rng) < 0.5)
        c->min_trade_cash = b->min_trade_cash;
    if (rnd01(rng) < 0.5) c->rsi_period = b->rsi_period;
    if (rnd01(rng) < 0.5)
        c->entry_rsi = b->entry_rsi;
    if (rnd01(rng) < 0.5)
        c->exit_rsi = b->exit_rsi;

    (void)cfg;
}

static void mutate(unsigned long long* rng, const GAConfig* cfg, GAIndividual* x) {
    //gene-wise mutation with cfg->mutation_rate probability
    if (rnd01(rng) < cfg->mutation_rate) x->fast_period = rnd_int(rng, cfg->fast_period.min, cfg->fast_period.max);
    if (rnd01(rng) < cfg->mutation_rate) x->slow_period = rnd_int(rng, cfg->slow_period.min, cfg->slow_period.max);

    if (rnd01(rng) < cfg->mutation_rate) {
        double v = cfg->stop_loss_pct.min + rnd01(rng) * (cfg->stop_loss_pct.max - cfg->stop_loss_pct.min);
        v = round_step(v, cfg->stop_loss_pct.step);
        x->stop_loss_pct = clampd(v, cfg->stop_loss_pct.min, cfg->stop_loss_pct.max);
    }

    if (rnd01(rng) < cfg->mutation_rate) {
        double v = cfg->take_profit_pct.min + rnd01(rng) * (cfg->take_profit_pct.max - cfg->take_profit_pct.min);
        v = round_step(v, cfg->take_profit_pct.step);
        x->take_profit_pct = clampd(v, cfg->take_profit_pct.min, cfg->take_profit_pct.max);
    }

    if (rnd01(rng) < cfg->mutation_rate) x->cooldown_bars = rnd_int(rng, cfg->cooldown_bars.min, cfg->cooldown_bars.max);
    if (rnd01(rng) < cfg->mutation_rate) x->max_entries_per_day = rnd_int(rng, cfg->max_entries_per_day.min, cfg->max_entries_per_day.max);

    if (rnd01(rng) < cfg->mutation_rate) x->rsi_period = rnd_int(rng, cfg->rsi_period.min, cfg->rsi_period.max);

    if (rnd01(rng) < cfg->mutation_rate)
    {
        x->max_positions = rnd_int(rng,
                                   cfg->max_positions_range.min,
                                   cfg->max_positions_range.max);
    }

    if (rnd01(rng) < cfg->mutation_rate)
    {
        double v = cfg->max_symbol_exposure_pct_range.min +
                   rnd01(rng) * (cfg->max_symbol_exposure_pct_range.max - cfg->max_symbol_exposure_pct_range.min);
        v = round_step(v, cfg->max_symbol_exposure_pct_range.step);
        x->max_symbol_exposure_pct =
            clampd(v,
                   cfg->max_symbol_exposure_pct_range.min,
                   cfg->max_symbol_exposure_pct_range.max);
    }

    if (rnd01(rng) < cfg->mutation_rate)
        x->entry_rsi = rnd_int(rng, 20, 45);

    if (rnd01(rng) < cfg->mutation_rate)
        x->exit_rsi = rnd_int(rng, 45, 75);

    if (rnd01(rng) < cfg->mutation_rate)
    {
        double v = cfg->min_trade_cash_range.min +
                   rnd01(rng) * (cfg->min_trade_cash_range.max - cfg->min_trade_cash_range.min);
        v = round_step(v, cfg->min_trade_cash_range.step);
        x->min_trade_cash =
            clampd(v,
                   cfg->min_trade_cash_range.min,
                   cfg->min_trade_cash_range.max);
    }

    repair_rules(cfg, x);
}

static const char* ind_type_to_str(IndicatorType t) {
    switch (t) {
        case IND_SMA: return "SMA";
        case IND_RSI: return "RSI";
        default: return "SMA";
    }
}

static const char* op_to_str(OpType t) {
    switch (t) {
        case OP_CROSSES_ABOVE: return "crosses_above";
        case OP_CROSSES_BELOW: return "crosses_below";
        case OP_GT: return "gt";
        case OP_LT: return "lt";
        default: return "gt";
    }
}

static int write_strategy_json(const char* path, const Strategy* s) {
    FILE* f = fopen(path, "wb");
    if (!f) return 1;

    fprintf(f, "{\n");
    fprintf(f, "  \"name\": \"%s\",\n", s->name);
    fprintf(f, "  \"timeframe\": \"%s\",\n", s->timeframe);
    fprintf(f, "  \"side\": \"%s\",\n", s->side);

    fprintf(f, "  \"risk\": {\n");
    fprintf(f, "    \"initial_cash\": %.2f,\n", s->initial_cash);
    fprintf(f, "    \"position_size_pct\": %.2f,\n", s->position_size_pct);
    fprintf(f, "    \"stop_loss_pct\": %.6f,\n", s->stop_loss_pct);
    fprintf(f, "    \"take_profit_pct\": %.6f,\n", s->take_profit_pct);
    fprintf(f, "    \"fee_bps\": %.6f,\n", s->fee_bps);
    fprintf(f, "    \"slippage_bps\": %.6f,\n", s->slippage_bps);
    fprintf(f, "    \"eod_close\": %s,\n", s->eod_close ? "true" : "false");
    fprintf(f, "    \"max_positions\": %d,\n", s->max_positions);
    fprintf(f, "    \"max_entries_per_day\": %d,\n", s->max_entries_per_day);
    fprintf(f, "    \"cooldown_bars\": %d,\n", s->cooldown_bars);
    fprintf(f, "    \"position_size_mode\": \"%s\",\n", s->position_size_mode);
    fprintf(f, "    \"max_symbol_exposure_pct\": %.6f,\n", s->max_symbol_exposure_pct);
    fprintf(f, "    \"min_trade_cash\": %.6f\n", s->min_trade_cash);
    fprintf(f, "  },\n");

    fprintf(f, "  \"indicators\": [\n");
    for (int i = 0; i < s->indicator_count; i++)
    {
        const IndicatorSpec *is = &s->indicators[i];
        fprintf(f, "    {\"key\":\"%s\",\"type\":\"%s\",\"period\":%d}%s\n",
                is->key, ind_type_to_str(is->type), is->period,
                (i + 1 < s->indicator_count) ? "," : "");
    }
    fprintf(f, "  ],\n");

    fprintf(f, "  \"rules\": {\n");
    // entry
    fprintf(f, "    \"entry\": [\n");
    for (int i = 0; i < s->entry_count; i++)
    {
        const Condition *c = &s->entry_conds[i];
        fprintf(f, "      {\"op\":\"%s\",\"a\":\"%s\",\"b\":", op_to_str(c->op), c->a);
        if (c->b_is_number)
            fprintf(f, "%.6f}%s\n", c->b_number, (i + 1 < s->entry_count) ? "," : "");
        else
            fprintf(f, "\"%s\"}%s\n", c->b_key, (i + 1 < s->entry_count) ? "," : "");
    }
    fprintf(f, "    ],\n");

    // exit array
    fprintf(f, "    \"exit\": [\n");
    for (int i = 0; i < s->exit_count; i++)
    {
        const Condition *c = &s->exit_conds[i];
        fprintf(f, "      {\"op\":\"%s\",\"a\":\"%s\",\"b\":",
                op_to_str(c->op), c->a);
        if (c->b_is_number)
            fprintf(f, "%.6f}%s\n", c->b_number, (i + 1 < s->exit_count) ? "," : "");
        else
            fprintf(f, "\"%s\"}%s\n", c->b_key, (i + 1 < s->exit_count) ? "," : "");
    }
    fprintf(f, "    ]\n");
    fprintf(f, "  }\n");

    fprintf(f, "}\n");
    fclose(f);
    return 0;
}

static void path_join(char* out, size_t out_sz, const char* dir, const char* file) {
#if defined(_WIN32)
    snprintf(out, out_sz, "%s\\%s", dir, file);
#else
    snprintf(out, out_sz, "%s/%s", dir, file);
#endif
}

int ga_run(const GAConfig* cfg, Universe* u, const Strategy* template_strat, const char* run_dir) {
    if (!cfg || !u || !template_strat || !run_dir) return 1;

    GAState st;
    memset(&st, 0, sizeof(st));
    st.n = cfg->population;
    st.rng = cfg->random_seed ? cfg->random_seed : 1337ULL;

    st.pop = (GAIndividual*)calloc((size_t)st.n,  sizeof(GAIndividual));
    st.next = (GAIndividual*)calloc((size_t)st.n, sizeof(GAIndividual));
    if (!st.pop || !st.next) {
        free(st.pop);
        free(st.next);
        return 2;
    }

    //progress.csv
    char prog_path[512];
    path_join(prog_path, sizeof(prog_path), run_dir, "progress.csv");
    FILE* prog = fopen(prog_path, "wb");
    if (!prog) {
        free(st.pop);
        free(st.next);
        return 3;
    }
    fprintf(prog, "gen,best_fitness,best_final_cash,best_max_drawdown,best_trades,avg_fitness\n");

    //init population
    for (int i = 0; i < st.n; i++) random_individual(cfg, &st.rng, &st.pop[i]);

    GAIndividual global_best;
    memset(&global_best, 0, sizeof(global_best));
    global_best.fitness = -1e300;

    for (int gen = 0; gen < cfg->generations; gen++) {
        //evaluate
        double sumfit = 0.0;
        for (int i = 0; i < st.n; i++) {
            int rc = eval_individual(cfg, u, template_strat, &st.pop[i]);
            if (rc != 0) {
                st.pop[i].fitness = -1e300;
                st.pop[i].final_cash = 0.0;
                st.pop[i].max_drawdown = 1.0;
                st.pop[i].trades = 0;
            }
            sumfit += st.pop[i].fitness;
        }

        //sort by fitness
        qsort(st.pop, (size_t)st.n, sizeof(GAIndividual), cmp_fit_desc);

        GAIndividual best = st.pop[0];
        double avg = sumfit / (double)st.n;

        if (best.fitness > global_best.fitness) global_best = best;

        //log
        fprintf(prog, "%d,%.8f,%.2f,%.8f,%d,%.8f\n", gen, best.fitness, best.final_cash,best.max_drawdown,best.trades,avg);
        fflush(prog);

        printf("GEN %d/%d | best_fit=%.6f | cash=%.2f | maxDD=%.4f | trades=%d | avg_fit=%.6f\n", gen + 1, cfg->generations, best.fitness, best.final_cash, best.max_drawdown, best.trades, avg);

        fflush(stdout);

        //build next gen: elitism
        int out_i = 0;
        int elite = cfg->elite_keep;
        if (elite > st.n) elite = st.n;
        for (int i = 0; i < elite; i++) st.next[out_i++] = st.pop[i];

        //fill rest
        while (out_i < st.n) {
            GAIndividual p1 = tournament_select(cfg, &st.rng, st.pop, st.n);
            GAIndividual child = p1;

            if (rnd01(&st.rng) < cfg->crossover_rate) {
                GAIndividual p2 = tournament_select(cfg, &st.rng, st.pop, st.n);
                crossover_uniform(&st.rng, cfg, &p1, &p2, &child);
            }

            mutate(&st.rng, cfg, &child);

            //reset evaluated fields
            child.fitness = -1e300;
            child.final_cash = 0.0;
            child.max_drawdown = 0.0;
            child.trades = 0;

            st.next[out_i++] = child;
        }

        //swap
        GAIndividual* tmp = st.pop;
        st.pop = st.next;
        st.next = tmp;
    }

    fclose(prog);

    //export best strategy + run a final backtest and write summary/trades/equity
    Strategy bests = *template_strat;
    apply_individual_to_strategy(cfg, &global_best, &bests);

    //rebuild indicators for best + run once for outputs
    if (universe_build_indicators(u, &bests) != 0) {
        fprintf(stderr, "GA: universe_build_indicators failed for best\n");
    } else {
        BacktestResult r;
        backtest_result_init(&r);

        if (backtest_portfolio_run(u, &bests, &r) == 0) {
            report_ensure_dir(run_dir);

            //best_strategy.json
            char bs_path[512];
            path_join(bs_path, sizeof(bs_path), run_dir, "best_strategy.json");
            if (write_strategy_json(bs_path, &bests) != 0) fprintf(stderr, "WARN: failed to write best_strategy.json\n");

            //reports
            if (report_write_trades_csv(run_dir, &r) != 0) fprintf(stderr, "WARN: failed to write trades.csv\n");
            if (report_write_equity_csv(run_dir, &r) != 0) fprintf(stderr, "WARN: failed to write equity.csv\n");
            if(report_write_summary_json(run_dir, &r) != 0) fprintf(stderr, "WARN: failed to write summary.json\n");

            backtest_result_free(&r);
        } else {
            fprintf(stderr, "GA: best backtest run failed\n");
            backtest_result_free(&r);
        }
    }

    printf("\nGA DONE. Best:\n");
    printf(
        "  fast=%d slow=%d entry_rsi=%d exit_rsi=%d SL=%.3f TP=%.3f cooldown=%d max_entries/day=%d max_positions=%d max_sym_exp=%.2f min_trade_cash=%.2f\n",
        global_best.fast_period,
        global_best.slow_period,
        global_best.entry_rsi,
        global_best.exit_rsi,
        global_best.stop_loss_pct,
        global_best.take_profit_pct,
        global_best.cooldown_bars,
        global_best.max_entries_per_day,
        global_best.max_positions,
        global_best.max_symbol_exposure_pct,
        global_best.min_trade_cash);
    printf("Outputs in: %s\n", run_dir);

    free(st.pop);
    free(st.next);
    return 0;
}