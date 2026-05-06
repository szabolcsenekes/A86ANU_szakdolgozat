#include <stdio.h>
#include <string.h>
#include <math.h>

#include "csv.h"
#include "strategy.h"
#include "indicators.h"
#include "backtest.h"
#include "report.h"
#include "universe.h"
#include "backtest_portfolio.h"
#define JSMN_HEADER
#include "jsmn.h"

static void usage(const char *prog)
{
    fprintf(stderr, "Usage:\n   %s --data <csv_file> --strategy <strategy.json> [--out <dir>]\n", prog);
}

static void print_last_value(const char *key, const double *series, size_t n)
{
    if (!series || n == 0)
    {
        printf("  %s: n/a\n", key);
        return;
    }

    double v = series[n - 1];
    if (isnan(v))
    {
        for (size_t i = n; i-- > 0;)
        {
            if (!isnan(series[i]))
            {
                v = series[i];
                printf("  %s: %.6f (last valid at index %zu)\n", key, v, i);
                return;
            }
        }
        printf("  %s: n/a\n", key);
        return;
    }

    printf("  %s: %.6f\n", key, v);
}

int main(int argc, char **argv)
{
    const char *data_path = NULL;
    const char *strat_path = NULL;
    const char *out_dir = "out";

    for (int i = 1; i < argc; i++)
    {
        if (strcmp(argv[i], "--data") == 0)
        {
            if (i + 1 >= argc)
            {
                fprintf(stderr, "ERROR: --data requires a value\n");
                usage(argv[0]);
                return 1;
            }
            data_path = argv[++i];
        }
        else if (strcmp(argv[i], "--strategy") == 0)
        {
            if (i + 1 >= argc)
            {
                fprintf(stderr, "ERROR: --strategy requires a value\n");
                usage(argv[0]);
                return 1;
            }
            strat_path = argv[++i];
        }
        else if (strcmp(argv[i], "--out") == 0)
        {
            if (i + 1 >= argc)
            {
                fprintf(stderr, "ERROR: --out requires a value\n");
                usage(argv[0]);
                return 1;
            }
            out_dir = argv[++i];
        }
        else if (strcmp(argv[i], "--help") == 0)
        {
            usage(argv[0]);
            return 0;
        }
        else
        {
            fprintf(stderr, "ERROR: unknown argument: %s\n", argv[i]);
            usage(argv[0]);
            return 1;
        }
    }

    if (!data_path || !strat_path)
    {
        fprintf(stderr, "ERROR: --data and --strategy are required\n");
        usage(argv[0]);
        return 1;
    }

    BarArray bars;
    bars_init(&bars);

    int is_combined = 0;
    if (csv_is_combined_file(data_path, &is_combined) != 0)
    {
        fprintf(stderr, "ERROR: cannot read CSV header\n");
        return 1;
    }

    if (is_combined)
    {
        if (csv_load_ohlcv_combined(data_path, &bars) != 0)
        {
            fprintf(stderr, "ERROR: failed to load combined CSV data\n");
            bars_free(&bars);
            return 1;
        }
        printf("Loaded combined bars: %zu\n", bars.size);
    }
    else
    {
        if (csv_load_ohlcv(data_path, &bars) != 0)
        {
            fprintf(stderr, "ERROR: failed to load single CSV data\n");
            bars_free(&bars);
            return 1;
        }
        printf("Loaded single bars: %zu\n", bars.size);
    }

    if (bars.size > 0)
    {
        printf("First: %s %s close=%.6f\n",
               bars.data[0].timestamp,
               bars.data[0].symbol,
               bars.data[0].close);

        printf("Last : %s %s close=%.6f\n",
               bars.data[bars.size - 1].timestamp,
               bars.data[bars.size - 1].symbol,
               bars.data[bars.size - 1].close);
    }

    printf("CSV loaded successfully.\n");

    Strategy s;
    if (strategy_load_from_json_file(strat_path, &s) != 0)
    {
        fprintf(stderr, "ERROR: failed to load/validate strategy JSON\n");
        bars_free(&bars);
        return 1;
    }

    printf("Strategy JSON loaded OK\n");
    strategy_print(&s);

    if (is_combined)
    {
        Universe u;
        if (universe_build_from_combined(&bars, &u) != 0)
        {
            fprintf(stderr, "ERROR: failed to build universe\n");
            bars_free(&bars);
            return 1;
        }

        printf("Universe symbols: %zu\n", u.count);
        for (size_t i = 0; i < u.count; i++)
        {
            printf("  %s bars=%zu first=%s last=%s\n",
                   u.syms[i].symbol,
                   u.syms[i].bars.size,
                   (u.syms[i].bars.size ? u.syms[i].bars.data[0].timestamp : "-"),
                   (u.syms[i].bars.size ? u.syms[i].bars.data[u.syms[i].bars.size - 1].timestamp : "-"));
        }

        if (universe_build_indicators(&u, &s) != 0)
        {
            fprintf(stderr, "ERROR: failed to build indicators for universe\n");
            universe_free(&u);
            bars_free(&bars);
            return 1;
        }

        printf("Universe indicators built OK for %zu symbols\n", u.count);

        BacktestResult r;
        backtest_result_init(&r);

        if (backtest_portfolio_run(&u, &s, &r) != 0)
        {
            fprintf(stderr, "ERROR: portfolio backtest failed\n");
            backtest_result_free(&r);
            universe_free(&u);
            bars_free(&bars);
            return 1;
        }

        report_ensure_dir(out_dir);
        if (report_write_trades_csv(out_dir, &r) != 0)
            fprintf(stderr, "WARN: failed to write trades.csv\n");
        if (report_write_equity_csv(out_dir, &r) != 0)
            fprintf(stderr, "WARN: failed to write equity.csv\n");
        if (report_write_summary_json(out_dir, &r) != 0)
            fprintf(stderr, "WARN: failed to write summary.json\n");

        printf("\nWrote outputs to: %s\n", out_dir);

        universe_free(&u);
        report_free_result(&r);
    }
    else
    {
        IndicatorSet ind;
        if (indicators_build(&bars, &s, &ind) != 0)
        {
            fprintf(stderr, "ERROR: failed to compute indicators\n");
            bars_free(&bars);
            return 1;
        }

        BacktestResult r;
        backtest_result_init(&r);

        if (backtest_run(&bars, &s, &ind, &r) != 0)
        {
            fprintf(stderr, "ERROR: single-symbol backtest failed\n");
            backtest_result_free(&r);
            indicators_free(&ind);
            bars_free(&bars);
            return 1;
        }

        report_ensure_dir(out_dir);
        if (report_write_trades_csv(out_dir, &r) != 0)
            fprintf(stderr, "WARN: failed to write trades.csv\n");
        if (report_write_equity_csv(out_dir, &r) != 0)
            fprintf(stderr, "WARN: failed to write equity.csv\n");
        if (report_write_summary_json(out_dir, &r) != 0)
            fprintf(stderr, "WARN: failed to write summary.json\n");

        printf("\nWrote outputs to: %s\n", out_dir);

        printf("\nIndicator last values (at last bar close):\n");
        for (int i = 0; i < s.indicator_count; i++)
        {
            const char *key = s.indicators[i].key;
            double *series = indicators_get(&ind, key);
            print_last_value(key, series, ind.n);
        }

        report_free_result(&r);
        indicators_free(&ind);
    }

    bars_free(&bars);
    return 0;
}