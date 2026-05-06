#include "report.h"
#include "backtest_portfolio.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
    #include <direct.h>
    #define MKDIR(path) _mkdir(path)
#else
    #include <sys/stat.h>
    #include <sys/types.h>
    #define MKDIR(path) mkdir(path, 0755)
#endif

static void path_join(char* out, size_t out_sz, const char* dir, const char* file) {
    #if defined(_WIN32)
        snprintf(out, out_sz, "%s\\%s", dir, file);
    #else
        snprintf(out, out_sz, "%s/%s", dir, file);
    #endif
}

int report_ensure_dir(const char* out_dir) {
    if (!out_dir || !out_dir[0]) return 1;
    int rc = MKDIR(out_dir);
    (void)rc;
    return 0;
}

int report_write_trades_csv(const char* out_dir, const BacktestResult* r) {
    if (!out_dir || !r) return 1;
    char path[512];
    path_join(path, sizeof(path), out_dir, "trades.csv");

    FILE* f = fopen(path, "wb");
    if (!f) return 2;

    fprintf(f, "symbol,entry_ts,exit_ts,entry_px,exit_px,qty,pnl,pnl_pct\n");
    for (size_t i = 0; i < r->trades_count; i++) {
        const Trade* t = &r->trades[i];
        fprintf(f, "%s,%s,%s,%.8f,%.8f,%.8f,%.2f,%.6f\n", t->symbol, t->entry_ts, t->exit_ts, t->entry_px, t->exit_px, t->qty, t->pnl, t->pnl_pct);
    }

    fclose(f);
    return 0;
}

int report_write_equity_csv(const char* out_dir, const BacktestResult* r) {
    if (!out_dir || !r) return 1;
    char path[512];
    path_join(path, sizeof(path), out_dir, "equity.csv");

    FILE* f = fopen(path, "wb");
    if (!f) return 2;

    fprintf(f, "timestamp,equity\n");
    for (size_t i = 0; i < r->equity_count; i++) {
        const EquityPoint* p = &r->equity[i];
        fprintf(f, "%s,%.2f\n", p->ts, p->equity);
    }

    fclose(f);
    return 0;
}

int report_write_summary_json(const char *out_dir, const BacktestResult *r) {
    if (!out_dir || !r) return 1;
    char path[512];
    path_join(path, sizeof(path), out_dir, "summary.json");

    FILE* f = fopen(path, "wb");
    if (!f) return 2;

    double winrate = (r->exits > 0) ? (100 * (double)r->wins / (double)r->exits) : 0.0;

    fprintf(f,
        "{\n"
        "  \"initial_cash\": %.2f,\n"
        "  \"final_cash\": %.2f,\n"
        "  \"gross_pnl\": %.2f,\n"
        "  \"entries\": %d,\n"
        "  \"exits\": %d,\n"
        "  \"wins\": %d,\n"
        "  \"win_rate_pct\":%.6f,\n"
        "  \"trades\": %zu,\n"
        "  \"equity_points\": %zu\n"
        "}\n",
        r->initial_cash, r->final_cash, r->gross_pnl, r->entries, r->exits, r->wins, winrate, r->trades_count, r->equity_count
    );

    fclose(f);
    return 0;
}

void report_free_result(BacktestResult* r) {
    if (!r) return;
    free(r->trades);
    free(r->equity);
    memset(r, 0, sizeof(*r));
}