#ifdef _WIN32
#include <direct.h>
#include <windows.h>
#endif

#include "ga_config.h"
#include "ga.h"

#include "csv.h"
#include "strategy.h"
#include "universe.h"
#include "report.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

static void usage(const char* prog) {
    fprintf(stderr, "Usage:\n  %s --config <ga_config.json>\n", prog);
}

static void path_join(char* out, size_t out_sz, const char* dir, const char* file) {
#if defined(_WIN32)
    snprintf(out, out_sz, "%s\\%s", dir, file);
#else
    snprintf(out, out_sz, "%s/%s", dir, file);
#endif
}

static void make_run_dir(char* out, size_t out_sz, const char* root) {
    //out_root/run_YYYYMMDD_HHMMSS
    time_t t = time(NULL);
    struct tm tmv;
#if defined(_WIN32)
    localtime_s(&tmv, &t);
#else
    localtime_r(&t, &tmv);
#endif
    char stamp[64];
    snprintf(stamp, sizeof(stamp), "run_%04d%02d%02d_%02d%02d%02d", tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday, tmv.tm_hour, tmv.tm_min, tmv.tm_sec);

    if (root && root[0]) path_join(out, out_sz, root, stamp);
    else snprintf(out, out_sz, "out/ga_runs/%s", stamp);
}

int main(int argc, char** argv) {
    const  char* cfg_path = NULL;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--config") == 0) {
            if (i + 1 >= argc) {
                usage(argv[0]);
                return 1;
            }
            cfg_path = argv[++i];
        } else if (strcmp(argv[i], "--help") == 0) {
            usage(argv[0]);
            return 0;
        } else {
            fprintf(stderr, "Unknown arg: %s\n", argv[i]);
            usage(argv[0]);
            return 1;
        }
    }

    if (!cfg_path) {
        usage(argv[0]);
        return 1;
    }

    GAConfig cfg;
#ifdef _WIN32
    char abs_cfg[MAX_PATH];
    GetFullPathNameA(cfg_path, MAX_PATH, abs_cfg, NULL);

    char cwd[1024];
    _getcwd(cwd, sizeof(cwd));
    fprintf(stderr, "CWD: %s\n", cwd);
    fprintf(stderr, "CFG ABS: %s\n", abs_cfg);

    if (ga_config_load(abs_cfg, &cfg) != 0)
    {
        fprintf(stderr, "ERROR: failed to load GA config: %s\n", abs_cfg);
        return 2;
    }
#else
    if (ga_config_load(cfg_path, &cfg) != 0)
    {
        fprintf(stderr, "ERROR: failed to load GA config: %s\n", cfg_path);
        return 2;
    }
#endif

    if (!cfg.data[0] || !cfg.strategy_template[0]) {
        fprintf(stderr, "ERROR: ga_config must define 'data' and 'strategy_template'\n");
        return 3;
    }

    //load combined CSV
    BarArray bars;
    bars_init(&bars);

    if (csv_load_ohlcv_combined(cfg.data, &bars) != 0) {
        fprintf(stderr, "ERROR: failed to load combined CSV: %s\n", cfg.data);
        bars_free(&bars);
        return 4;
    }
    printf("Loaded combined bars: %zu\n", bars.size);

    //build universe
    Universe u;
    if (universe_build_from_combined(&bars, &u) != 0) {
        fprintf(stderr, "ERROR: failed to build universe\n");
        bars_free(&bars);
        return 5;
    }
    printf("Universe symbols: %zu\n", u.count);

    //load template strategy
    Strategy tpl;
    if (strategy_load_from_json_file(cfg.strategy_template, &tpl) != 0) {
        fprintf(stderr, "ERROR: failed to load strategy template: %s\n", cfg.strategy_template);
        universe_free(&u);
        bars_free(&bars);
        return 6;
    }
    printf("Template strategy loaded: %s\n", tpl.name);

    //ensure out_root exists(best-effort)
    if (cfg.out_root[0]) report_ensure_dir(cfg.out_root);

    char run_dir[512];
    make_run_dir(run_dir, sizeof(run_dir), cfg.out_root[0] ? cfg.out_root : "out/ga_runs");
    report_ensure_dir(run_dir);

    printf("GA run dir: %s\n", run_dir);

    int rc = ga_run(&cfg, &u, &tpl, run_dir);

    universe_free(&u);
    bars_free(&bars);
    return rc;
}