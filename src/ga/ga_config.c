#include "ga_config.h"

#define JSMN_HEADER
#include "jsmn.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char* read_file_all(const char* path, size_t* out_len) {
    FILE* f = fopen(path, "rb");
    if (!f) return NULL;

    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return NULL;
    }

    long n = ftell(f);
    if (n < 0) {
        fclose(f);
        return NULL;
    }

    if (fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return NULL;
    }

    char* buf = (char*)malloc((size_t)n + 1);
    if (!buf) {
        fclose(f);
        return NULL;
    }

    size_t got = fread(buf, 1, (size_t)n, f);
    fclose(f);

    if (got != (size_t)n) {
        free(buf);
        return NULL;
    }

    buf[n] = '\0';
    if (out_len) *out_len = (size_t)n;
    return buf;
}

static int tok_len(const jsmntok_t* t) {
    return t->end - t->start;
}

static int tok_streq(const char* json, const jsmntok_t* t, const char* s) {
    int n = tok_len(t);
    return (t->type == JSMN_STRING && (int)strlen(s) == n && strncmp(json + t->start, s, (size_t)n) == 0);
}

static void tok_copy(char* dst, size_t dstsz, const char* json, const jsmntok_t* t) {
    int n = tok_len(t);
    if ((size_t)n >= dstsz) n = (int)dstsz - 1;
    memcpy(dst, json + t->start, (size_t)n);
    dst[n] = '\0';
}

static double tok_tod(const char* json, const jsmntok_t* t) {
    char buf[64];
    tok_copy(buf,  sizeof(buf), json, t);
    return strtod(buf, NULL);
}

static int tok_toi(const char* json, const jsmntok_t* t) {
    char buf[64];
    tok_copy(buf, sizeof(buf), json, t);
    return (int)strtol(buf, NULL, 10);
}

static unsigned long long tok_tou64(const char* json, const jsmntok_t* t) {
    char buf[64];
    tok_copy(buf, sizeof(buf),  json, t);
    return (unsigned long long)strtoull(buf, NULL, 10);
}

static int tok_tobool(const char* json, const jsmntok_t* t) {
    int n = tok_len(t);
    const char* p = json + t->start;
    if (t->type != JSMN_PRIMITIVE) return 0;
    if (n == 4 && strncmp(p, "true", 4) == 0) return 1;
    if (n == 5 && strncmp(p, "false", 5) == 0) return 0;
    return 0;
}

//Find value token index for a key in an object token
static int obj_get(const char* json, jsmntok_t* toks, int tokcount, int obj_i, const char* key) {
    (void)json;
    if (obj_i < 0 || obj_i >= tokcount) return -1;
    if (toks[obj_i].type != JSMN_OBJECT) return -1;

    for (int i = obj_i + 1; i < tokcount; i++) {
        if (toks[i].parent != obj_i) continue;
        if (toks[i].type != JSMN_STRING) continue;
        if (tok_streq(json, &toks[i], key)) {
            int v = i + 1;
            if (v >= tokcount) return -1;
            return v;
        }
    }

    return -1;
}

static void defaults(GAConfig* c) {
    memset(c, 0, sizeof(*c));

    c->population = 40;
    c->generations = 25;
    c->elite_keep = 6;
    c->tournament_k = 5;
    c->mutation_rate = 0.20;
    c->crossover_rate = 0.60;
    c->random_seed = 1337;

    strcpy(c->timeframe, "15m");
    strcpy(c->side, "long_only");
    c->max_positions = 5;
    strcpy(c->position_size_mode, "equal_weight");
    c->max_symbol_exposure_pct = 25.0;
    c->min_trade_cash = 200.0;

    c->fast_period.min = 5; c->fast_period.max = 30;
    c->slow_period.min = 20; c->slow_period.max = 200;
    c->stop_loss_pct.min = 0.2; c->stop_loss_pct.max = 2.0; c->stop_loss_pct.step = 0.1;
    c->take_profit_pct.min = 0.2; c->take_profit_pct.max = 3.0; c->take_profit_pct.step = 0.1;
    c->cooldown_bars.min = 0; c->cooldown_bars.max = 20;
    c->max_entries_per_day.min = 1; c->max_entries_per_day.max = 30;

    c->rsi_period.min = 7;
    c->rsi_period.max = 21;

    c->force_fast_lt_slow = 1;

    c->w_final_cash = 1.0;
    c->w_gross_pnl = 0.0;
    c->w_max_drawdown = -0.7;
    c->w_trades = -0.02;
    c->min_trades = 30;
    c->min_trades_penalty = 300.0;

    c->max_positions_range.min = 3;
    c->max_positions_range.max = 8;

    c->max_symbol_exposure_pct_range.min = 10.0;
    c->max_symbol_exposure_pct_range.max = 40.0;
    c->max_symbol_exposure_pct_range.step = 5.0;

    c->min_trade_cash_range.min = 100.0;
    c->min_trade_cash_range.max = 400.0;
    c->min_trade_cash_range.step = 50.0;
}

static void parse_int_range(const char* json, jsmntok_t* toks, int tokcount, int obj_i, GAIntRange* r) {
    int mi = obj_get(json, toks, tokcount, obj_i, "min");
    int ma = obj_get(json, toks, tokcount, obj_i, "max");
    if (mi >= 0) r->min = tok_toi(json, &toks[mi]);
    if (ma >= 0) r->max = tok_toi(json, &toks[ma]);
}

static void parse_float_range(const char* json, jsmntok_t* toks, int tokcount, int obj_i, GAFloatRange* r) {
    int mi = obj_get(json, toks, tokcount, obj_i, "min");
    int ma = obj_get(json, toks, tokcount, obj_i, "max");
    int st = obj_get(json, toks, tokcount, obj_i, "step");
    if (mi >= 0) r->min = tok_toi(json, &toks[mi]);
    if (ma >= 0) r->max = tok_toi(json, &toks[ma]);
    if (st >= 0) r->step = tok_tod(json,  &toks[st]);
}

int ga_config_load(const char* path, GAConfig* out) {
    if (!path || !out) return 1;
    defaults(out);

    size_t len = 0;
    char* json = read_file_all(path, &len);
    if (!json) {
        fprintf(stderr, "ga_config: failed to read %s\n", path);
        return 2;
    }

    fprintf(stderr, "ga_config: read %zu bytes from %s\n", len, path);
    if (len >= 3)
    {
        fprintf(stderr, "ga_config: first bytes: %02X %02X %02X\n",
                (unsigned char)json[0], (unsigned char)json[1], (unsigned char)json[2]);
    }

    fprintf(stderr, "ga_config: first 128 chars:\n");
    for (size_t i = 0; i < 128 && i < len; i++)
    {
        unsigned char c = (unsigned char)json[i];
        if (c >= 32 && c <= 126)
            fputc(c, stderr);
        else
            fputc('.', stderr);
    }
    fputc('\n', stderr);

    fprintf(stderr, "ga_config: first 32 bytes hex:\n");
    for (size_t i = 0; i < 32 && i < len; i++)
    {
        fprintf(stderr, "%02X ", (unsigned char)json[i]);
    }
    fprintf(stderr, "\n");

    jsmn_parser p;
    jsmn_init(&p);

    int cap = 4096;
    jsmntok_t* toks = (jsmntok_t*)calloc((size_t)cap, sizeof(jsmntok_t));
    if (!toks) {
        free(json);
        return 3;
    }

    int tokcount = jsmn_parse(&p, json, (int)len, toks, cap);
    if (tokcount < 0) {
        fprintf(stderr, "ga_config: JSON parse error: %d\n", tokcount);
        free(toks);
        free(json);
        return 4;
    }

    int root = 0;
    if (toks[root].type != JSMN_OBJECT) {
        fprintf(stderr, "ga_config: root must be object\n");
        free(toks);
        free(json);
        return 5;
    }

    //top-level string
    int data_i = obj_get(json, toks, tokcount, root, "data");
    int out_i = obj_get(json, toks, tokcount, root, "out_root");
    int tpl_i = obj_get(json, toks, tokcount, root, "strategy_template");
    if (data_i >= 0) tok_copy(out->data, sizeof(out->data), json, &toks[data_i]);
    if (out_i >= 0) tok_copy(out->out_root, sizeof(out->out_root), json, &toks[out_i]);
    if (tpl_i >= 0) tok_copy(out->strategy_template, sizeof(out->strategy_template), json, &toks[tpl_i]);

    //top-level numbers
    int pop_i = obj_get(json, toks, tokcount, root, "population");
    int gen_i = obj_get(json, toks, tokcount, root, "generations");
    int elk_i = obj_get(json, toks, tokcount, root, "elite_keep");
    int tok_i = obj_get(json, toks, tokcount, root, "tournament_k");
    int mut_i = obj_get(json, toks, tokcount, root, "mutation_rate");
    int crs_i = obj_get(json, toks, tokcount, root, "crossover_rate");
    int rsd_i = obj_get(json, toks, tokcount, root, "random_seed");
    if (pop_i >= 0) out->population = tok_toi(json, &toks[pop_i]);
    if (gen_i >= 0) out->generations = tok_toi(json, &toks[gen_i]);
    if (elk_i >= 0) out->elite_keep = tok_toi(json, &toks[elk_i]);
    if (tok_i >= 0) out->tournament_k = tok_toi(json, &toks[tok_i]);
    if (mut_i >= 0) out->mutation_rate = tok_tod(json, &toks[mut_i]);
    if (crs_i >= 0) out->crossover_rate = tok_tod(json, &toks[crs_i]);
    if (rsd_i >= 0) out->random_seed = tok_tou64(json, &toks[rsd_i]);

    //constraints
    int cons_i = obj_get(json, toks, tokcount, root, "constraints");
    if (cons_i >= 0 && toks[cons_i].type == JSMN_OBJECT) {
        int tf_i = obj_get(json,  toks, tokcount, cons_i, "timeframe");
        int sd_i = obj_get(json, toks, tokcount, cons_i, "side");
        int mp_i = obj_get(json, toks, tokcount, cons_i, "max_positions");
        int psm_i = obj_get(json, toks, tokcount, cons_i, "position_size_mode");
        int mse_i = obj_get(json, toks, tokcount, cons_i, "max_symbol_exposure_pct");
        int mtc_i = obj_get(json, toks, tokcount, cons_i, "min_trade_cash");
        if (tf_i >= 0) tok_copy(out->timeframe, sizeof(out->timeframe), json, &toks[tf_i]);
        if (sd_i >= 0) tok_copy(out->side, sizeof(out->side), json, &toks[sd_i]);
        if (mp_i >= 0) out->max_positions = tok_toi(json, &toks[mp_i]);
        if (psm_i >= 0) tok_copy(out->position_size_mode, sizeof(out->position_size_mode), json, &toks[psm_i]);
        if (mse_i >= 0) out->max_symbol_exposure_pct = tok_tod(json, &toks[mse_i]);
        if (mtc_i >= 0) out->min_trade_cash = tok_tod(json, &toks[mtc_i]);
    }

    //search_space
    int ss_i = obj_get(json, toks, tokcount, root, "search_space");
    if (ss_i >= 0 && toks[ss_i].type == JSMN_OBJECT) {
        int f_i = obj_get(json, toks, tokcount, ss_i, "indicators.fast.period");
        int s_i = obj_get(json, toks, tokcount, ss_i, "indicators.slow.period");
        int sl_i = obj_get(json, toks, tokcount, ss_i, "risk.stop_loss_pct");
        int tp_i = obj_get(json, toks, tokcount, ss_i, "risk.take_profit_pct");
        int cd_i = obj_get(json, toks, tokcount, ss_i, "risk.cooldown_bars");
        int med_i = obj_get(json, toks, tokcount, ss_i, "risk.max_entries_per_day");
        int mp_i = obj_get(json, toks, tokcount, ss_i, "risk.max_positions");
        int mse_i = obj_get(json, toks, tokcount, ss_i, "risk.max_symbol_exposure_pct");
        int mtc_i = obj_get(json, toks, tokcount, ss_i, "risk.min_trade_cash");
        int rsi_i = obj_get(json, toks, tokcount, ss_i, "indicators.rsi.period");

        if (f_i >= 0 && toks[f_i].type == JSMN_OBJECT)
            parse_int_range(json, toks, tokcount, f_i, &out->fast_period);
        if (s_i >= 0 && toks[s_i].type == JSMN_OBJECT)
            parse_int_range(json, toks, tokcount, s_i, &out->slow_period);
        if (sl_i >= 0 && toks[sl_i].type == JSMN_OBJECT)
            parse_float_range(json, toks, tokcount, sl_i, &out->stop_loss_pct);
        if (tp_i >= 0 && toks[tp_i].type == JSMN_OBJECT)
            parse_float_range(json, toks, tokcount, tp_i, &out->take_profit_pct);
        if (cd_i >= 0 && toks[cd_i].type == JSMN_OBJECT)
            parse_int_range(json, toks, tokcount, cd_i, &out->cooldown_bars);
        if (med_i >= 0 && toks[med_i].type == JSMN_OBJECT)
            parse_int_range(json, toks, tokcount, med_i, &out->max_entries_per_day);

        if (mp_i >= 0 && toks[mp_i].type == JSMN_OBJECT)
            parse_int_range(json, toks, tokcount, mp_i, &out->max_positions_range);
        if (mse_i >= 0 && toks[mse_i].type == JSMN_OBJECT)
            parse_float_range(json, toks, tokcount, mse_i, &out->max_symbol_exposure_pct_range);
        if (mtc_i >= 0 && toks[mtc_i].type == JSMN_OBJECT)
            parse_float_range(json, toks, tokcount, mtc_i, &out->min_trade_cash_range);
        if (rsi_i >= 0 && toks[rsi_i].type == JSMN_OBJECT)
            parse_int_range(json, toks, tokcount, rsi_i, &out->rsi_period);
    }

    //rules
    int rules_i = obj_get(json, toks, tokcount, root, "rules");
    if (rules_i >= 0 && toks[rules_i].type == JSMN_OBJECT) {
        int ff_i = obj_get(json, toks, tokcount, rules_i, "force_fast_lt_slow");
        if (ff_i >= 0) out->force_fast_lt_slow = tok_tobool(json, &toks[ff_i]);
    }

    //fitness
    int fit_i = obj_get(json, toks, tokcount, root, "fitness");
    if (fit_i >= 0 && toks[fit_i].type == JSMN_OBJECT) {
        int w_i = obj_get(json, toks, tokcount, fit_i, "weights");
        if (w_i >= 0 && toks[w_i].type == JSMN_OBJECT) {
            int fc_i = obj_get(json, toks, tokcount, w_i, "final_cash");
            int gp_i = obj_get(json, toks, tokcount, w_i, "gross_pnl");
            int dd_i = obj_get(json, toks, tokcount, w_i, "max_drawdown");
            int tr_i = obj_get(json, toks, tokcount, w_i, "trades");
            if (fc_i >= 0) out->w_final_cash = tok_tod(json, &toks[fc_i]);
            if (gp_i >= 0) out->w_gross_pnl = tok_tod(json, &toks[gp_i]);
            if (dd_i >= 0) out->w_max_drawdown = tok_tod(json, &toks[dd_i]);
            if (tr_i >= 0) out->w_trades = tok_tod(json, &toks[tr_i]);
        }

        int p_i = obj_get(json, toks, tokcount, fit_i, "penalties");
        if (p_i >= 0 && toks[p_i].type == JSMN_OBJECT) {
            int mt_i = obj_get(json, toks, tokcount, p_i, "min_trades");
            int mp_i = obj_get(json, toks, tokcount, p_i, "min_trades_penalty");
            if (mt_i >= 0) out->min_trades = tok_toi(json, &toks[mt_i]);
            if (mp_i >= 0) out->min_trades_penalty = tok_tod(json, &toks[mp_i]);
        }
    }

    free(toks);
    free(json);

    if (out->population < 2) out->population = 2;
    if (out->elite_keep < 0) out->elite_keep = 0;
    if (out->elite_keep > out->population) out->elite_keep = out->population;

    return 0;
}