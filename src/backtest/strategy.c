#include "strategy.h"
#define JSMN_HEADER
#include "jsmn.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <stdio.h>

static void dief(const char* msg) {
    fprintf(stderr, "strategy: %s\n", msg);
}

static char* read_file_all(const char* path, size_t* out_len) {
    FILE* f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);

    if (n <= 0) {
        fclose(f);
        return NULL;
    }

    char* buf = (char*)malloc((size_t)n + 1);

    if (!buf) {
        fclose(f);
        return NULL;
    }

    if (fread(buf, 1, (size_t)n, f) != (size_t)n) {
        fclose(f);
        free(buf);
        return NULL;
    }

    buf[n] = '\0';
    fclose(f);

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
    tok_copy(buf, sizeof(buf), json, t);
    return strtod(buf, NULL);
}

static int tok_toi(const char* json, const jsmntok_t* t) {
    char buf[64];
    tok_copy(buf, sizeof(buf), json, t);
    return (int)strtol(buf, NULL, 10);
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
    if (toks[obj_i].type != JSMN_OBJECT) return -1;

    for (int i = obj_i + 1; i < tokcount; i++) {
        if (toks[i].parent !=obj_i) continue;
        if (toks[i].type != JSMN_STRING) continue; //key token
        if (tok_streq(json, &toks[i], key)) {
            int v = i + 1;
            if (v >= tokcount) return -1;
            return v;
        }
    }
    return -1;
}

static int parse_indicator_type(const char* s, IndicatorType* out) {
    if (strcmp(s, "SMA") == 0) {
        *out = IND_SMA;
        return 0;
    }

    if (strcmp(s, "RSI") == 0) {
        *out = IND_RSI;
        return 0;
    }

    return 1;
}

static int parse_op_type(const char* s, OpType* out) {
    if (strcmp(s, "crosses_above") == 0) {
        *out = OP_CROSSES_ABOVE;
        return 0;
    }

    if (strcmp(s, "crosses_below") == 0) {
        *out = OP_CROSSES_BELOW;
        return 0;
    }

    if (strcmp(s, "gt") == 0) {
        *out = OP_GT;
        return 0;
    }

    if (strcmp(s, "lt") == 0) {
        *out = OP_LT;
        return 0;
    }

    return 1;
}

int strategy_find_indicator(const Strategy* s, const char* key) {
    for (int i  = 0;  i < s->indicator_count; i++) {
        if (strcmp(s->indicators[i].key, key) == 0) return i;
    }
    return -1;
}

static int parse_condition(const char* json, jsmntok_t* toks, int tokcount, int cond_i, Condition* out) {
    memset(out, 0, sizeof(*out));

    int op_i = obj_get(json, toks, tokcount, cond_i, "op");
    int a_i = obj_get(json, toks, tokcount, cond_i, "a");
    int b_i = obj_get(json, toks, tokcount, cond_i, "b");
    if (op_i < 0 || a_i < 0 || b_i < 0) {
        dief("condition missing op/a/b");
        return 1;
    }

    char opbuf[32], abuf[32];
    tok_copy(opbuf, sizeof(opbuf), json, &toks[op_i]);
    tok_copy(abuf, sizeof(abuf), json, &toks[a_i]);

    if (parse_op_type(opbuf, &out->op) != 0) {
        dief("unknown op");
        return 1;
    }
    memcpy(out->a, abuf, sizeof(out->a) - 1);
    out->a[sizeof(out->a) - 1] ='\0';

    if (toks[b_i].type == JSMN_STRING) {
        out->b_is_number = 0;
        tok_copy(out->b_key, sizeof(out->b_key), json, &toks[b_i]);
    } else {
        out->b_is_number = 1;
        out->b_number = tok_tod(json, &toks[b_i]);
    }

    return 0;
}

static int validate_v1(const Strategy* s) {
    if (strcmp(s->timeframe, "15m") != 0) {
        dief("timeframe must be '15m'");
        return 1;
    }
    if (strcmp(s->side, "long_only") != 0) {
        dief("side must be 'long_only'");
        return 1;
    }
    if (!s->eod_close) {
        dief("risk.eod_close must be true");
        return 1;
    }

    if (s->indicator_count <= 0) {
        dief("indicators cannot be empty");
        return 1;
    }
    if (s->indicator_count >= 16) {
        dief("too many indicators");
        return 1;
    }

    if (s->position_size_pct < 1.0 || s->position_size_pct > 100.0) {
        dief("position_size_pct out of range(1..100)");
        return 1;
    }

    //indicators valid ranges
    for (int i = 0; i < s->indicator_count; i++) {
        if (s->indicators[i].period < 2 || s->indicators[i].period > 400) {
            dief("indicator period out of range(2..400)");
            return 1;
        }
    }

    if (s->exit_count < 1 || s->exit_count > 8) {
        dief("rules.exit size must be 1..8");
        return 1;
    }

    // references exist
    for (int i = 0; i < s->entry_count; i++)
    {
        if (strategy_find_indicator(s, s->entry_conds[i].a) < 0)
        {
            dief("entry.a references unknown indicator");
            return 1;
        }

        if (!s->entry_conds[i].b_is_number && strategy_find_indicator(s, s->entry_conds[i].b_key) < 0)
        {
            dief("entry.b references unknown indicator");
            return 1;
        }
    }
    for (int i = 0;  i < s->exit_count; i++) {
        if (strategy_find_indicator(s, s->exit_conds[i].a) < 0) {
            dief("exit.a references unkown indicator");
            return 1;
        }

        if (!s->exit_conds[i].b_is_number && strategy_find_indicator(s, s->exit_conds[i].b_key) < 0) {
            dief("exit.b references unknown indicator");
            return 1;
        }
    }

    if (strcmp(s->position_size_mode, "cash_pct") != 0 &&
        strcmp(s->position_size_mode, "equal_weight") != 0)
    {
        dief("risk.position_size_mode must be 'cash_pct' or 'equal_weight'");
        return 1;
    }

    if (s->max_symbol_exposure_pct <= 0.0 || s->max_symbol_exposure_pct > 100.0)
    {
        dief("risk.max_symbol_exposure_pct must be (0..100]");
        return 1;
    }

    if (s->min_trade_cash < 0.0)
    {
        dief("risk.min_trade_cash must be >= 0");
        return 1;
    }

    // op-specific rules
    if (s->entry_count < 1 || s->entry_count > 8)
    {
        dief("rules.entry size must be 1..8");
        return 1;
    }

    for (int i = 0; i < s->entry_count; i++)
    {
        if (strategy_find_indicator(s, s->entry_conds[i].a) < 0)
        {
            dief("entry.a references unknown indicator");
            return 1;
        }
        if (!s->entry_conds[i].b_is_number && strategy_find_indicator(s, s->entry_conds[i].b_key) < 0)
        {
            dief("entry.b references unknown indicator");
            return 1;
        }
        OpType op = s->entry_conds[i].op;
        if ((op == OP_CROSSES_ABOVE || op == OP_CROSSES_BELOW) && s->entry_conds[i].b_is_number)
        {
            dief("entry crosses_* requires b to be an indicator key(string)");
            return 1;
        }
    }

    for (int i = 0; i < s->exit_count; i++) {
        OpType op = s->exit_conds[i].op;
        if ((op == OP_CROSSES_ABOVE || op == OP_CROSSES_BELOW) && s->exit_conds[i].b_is_number) {
            dief("exit crosses_* requires b to be an indicator key(string)");
            return 1;
        }
    }

    if (s->max_positions < 1 || s->max_positions > 50) {
        dief("risk.max_positions must be 1..50");
        return 1;
    }

    if (s->max_entries_per_day < 0 || s->max_entries_per_day > 10000) {
        dief("risk.max_entries_per_day must be 0..10000");
        return 1;
    }

    if (s->cooldown_bars < 0 || s->cooldown_bars > 2000) {
        dief("risk.cooldown_bars must be 0..2000");
        return 1;
    }

    return 0;
}

int strategy_load_from_json_file(const char* filepath, Strategy* out) {
    if (!filepath || !out) return 1;
    memset(out, 0, sizeof(*out));

    //defaults
    snprintf(out->position_size_mode, sizeof(out->position_size_mode), "cash_pct");
    out->max_symbol_exposure_pct = 100.0;
    out->min_trade_cash = 0.0;

    size_t len = 0;
    char* json = read_file_all(filepath, &len);
    if (!json) {
        fprintf(stderr, "strategy: cannot read '%s' : %s\n", filepath, strerror(errno));
        return 1;
    }

    if (len > 200000) {
        dief("strategy: file too large to be a strategy JSON");
        free(json);
        return 1;
    }

    snprintf(out->position_size_mode, sizeof(out->position_size_mode), "%s", "cash_pct");

    out->max_symbol_exposure_pct = 100.0;
    out->min_trade_cash = 0.0;

    out->max_positions = 5;
    out->max_entries_per_day = 0;
    out->cooldown_bars = 0;

    //Tokenize
    const unsigned int MAXTOK = 4096;
    jsmntok_t* toks = (jsmntok_t*)calloc(MAXTOK, sizeof(jsmntok_t));

    jsmn_parser p;
    jsmn_init(&p);

    int tokcount = jsmn_parse(&p, json, len, toks, MAXTOK);
    if (tokcount < 0) {
        char emsg[160];
        snprintf(emsg, sizeof(emsg), "strategy: JSON parse failed (jsmn code=%d, len=%zu)", tokcount, (size_t)len);
        dief(emsg);
        free(toks);
        free(json);
        return 1;
    }

    if (toks[0].type != JSMN_OBJECT) {
        free(toks);
        free(json);
        dief("strategy: invalid JSON root (expected object)");
        return 1;
    }

    //name/timeframe/side
    int t_name = obj_get(json, toks, tokcount, 0, "name");
    int t_tf = obj_get(json, toks, tokcount, 0, "timeframe");
    int t_side = obj_get(json, toks, tokcount, 0, "side");
    if (t_name < 0 || t_tf < 0 || t_side < 0) {
        free(toks);
        free(json);
        dief("missing name/timeframe/side");
        return 1;
    }
    tok_copy(out->name, sizeof(out->name), json, &toks[t_name]);
    tok_copy(out->timeframe, sizeof(out->timeframe), json, &toks[t_tf]);
    tok_copy(out->side, sizeof(out->side), json, &toks[t_side]);

    //risk
    int t_risk = obj_get(json, toks, tokcount, 0, "risk");
    if (t_risk < 0 || toks[t_risk].type != JSMN_OBJECT) {
        free(toks);
        free(json);
        dief("missing risk object");
        return 1;
    }

    // optional v1.1 fields
    int t_mp = obj_get(json, toks, tokcount, t_risk, "max_positions");
    if (t_mp >= 0) out->max_positions = tok_toi(json, &toks[t_mp]);
    int t_med = obj_get(json, toks, tokcount, t_risk, "max_entries_per_day");
    if (t_med >= 0) out->max_entries_per_day = tok_toi(json, &toks[t_med]);
    int t_cd = obj_get(json, toks, tokcount, t_risk, "cooldown_bars");
    if (t_cd >= 0) out->cooldown_bars = tok_toi(json, &toks[t_cd]);

#define RISK_NUM(field, key) do { \
        int ti = obj_get(json, toks, tokcount, t_risk, key); \
        if (ti < 0) { free(toks); free(json); dief("missing risk field: " key); return 1;} \
        out->field = tok_tod(json, &toks[ti]); \
    } while(0)

        RISK_NUM(initial_cash, "initial_cash");
    RISK_NUM(position_size_pct, "position_size_pct");
    RISK_NUM(stop_loss_pct, "stop_loss_pct");
    RISK_NUM(take_profit_pct, "take_profit_pct");
    RISK_NUM(fee_bps, "fee_bps");
    RISK_NUM(slippage_bps, "slippage_bps");

    {
        int ti = obj_get(json, toks, tokcount, t_risk, "eod_close");
        if (ti < 0) {
            free(toks);
            free(json);
            dief("missing risk field: eod_close");
            return 1;
        }
        out->eod_close = tok_tobool(json, &toks[ti]);
    }

    //incidactors
    int t_inds = obj_get(json, toks, tokcount, 0, "indicators");
    if (t_inds < 0 || toks[t_inds].type != JSMN_OBJECT) {
        free(toks);
        free(json);
        dief("missing indicators object");
        return 1;
    }
    
    out->indicator_count = 0;
    for (int i = t_inds + 1; i < tokcount; i++) {
        if (toks[i].parent != t_inds) continue;
        if (toks[i].type != JSMN_STRING) continue; //key

        if (out->indicator_count >= 16) {
            free(toks);
            free(json);
            dief("too many indicators");
            return 1;
        }

        int key_tok = i;
        int val_tok = i + 1;
        if (val_tok >= tokcount || toks[val_tok].type != JSMN_OBJECT) {
            free(toks);
            free(json);
            dief("indicator spec must be object");
            return 1;
        }

        IndicatorSpec* is = &out->indicators[out->indicator_count];
        memset(is, 0, sizeof(*is));
        tok_copy(is->key, sizeof(is->key), json, &toks[key_tok]);

        int t_type = obj_get(json, toks, tokcount, val_tok, "type");
        int t_per = obj_get(json, toks, tokcount, val_tok, "period");
        if (t_type < 0 || t_per < 0) {
            free(toks);
            free(json);
            dief("indicator missing type/period");
            return 1;
        }

        char typebuf[16];
        tok_copy(typebuf, sizeof(typebuf), json, &toks[t_type]);
        if (parse_indicator_type(typebuf, &is->type) != 0) {
            free(toks);
            free(json);
            dief("unknown indicator type(allowed: SMA, RSI)");
            return 1;
        }
        is->period = tok_toi(json, &toks[t_per]);

        out->indicator_count++;

        //skip value subtree quickly: advance i until next token whose parent == t_inds
        i = val_tok;
        while (i + 1 < tokcount && toks[i + 1].parent != t_inds) i++;
    }

    //rules
    int t_rules = obj_get(json, toks, tokcount, 0, "rules");
    if (t_rules < 0 || toks[t_rules].type != JSMN_OBJECT) {
        free(toks);
        free(json);
        dief("missing rules object");
        return 1;
    }

    // entry
    int t_entry = obj_get(json, toks, tokcount, t_rules, "entry");
    if (t_entry < 0 || toks[t_entry].type != JSMN_ARRAY)
    {
        free(toks);
        free(json);
        dief("missing rules.entry array");
        return 1;
    }

    out->entry_count = 0;
    for (int i = t_entry + 1; i < tokcount; i++)
    {
        if (toks[i].parent != t_entry)
            continue;
        if (toks[i].type != JSMN_OBJECT)
            continue;
        if (out->entry_count >= 8)
        {
            free(toks);
            free(json);
            dief("too many entry conditions(max 8)");
            return 1;
        }
        if (parse_condition(json, toks, tokcount, i, &out->entry_conds[out->entry_count]) != 0)
        {
            free(toks);
            free(json);
            return 1;
        }
        out->entry_count++;
    }

    //exit array
    int t_exit = obj_get(json, toks, tokcount, t_rules, "exit");
    if (t_exit < 0 || toks[t_exit].type != JSMN_ARRAY) {
        free(toks);
        free(json);
        dief("missing rules.exit array");
        return 1;
    }

    out->exit_count = 0;
    //array elements are tokens whose parent == t_exit and are objects
    for (int i = t_exit + 1; i < tokcount; i++) {
        if (toks[i].parent != t_exit) continue;
        if (toks[i].type != JSMN_OBJECT) continue;

        if (out->exit_count >= 8) {
            free(toks);
            free(json);
            dief("too many exit conditions(max 8)");
            return 1;
        }
        if (parse_condition(json, toks, tokcount, i, &out->exit_conds[out->exit_count]) != 0) {
            free(toks);
            free(json);
            return 1;
        }
        out->exit_count++;
    }

    if (validate_v1(out) != 0) {
        free(toks);
        free(json);
        return 1;
    }

    free(toks);
    free(json);
    return 0;
}

static const char* ind_name(IndicatorType t) {
    return (t == IND_SMA) ? "SMA" : "RSI";
}

static const char* op_name(OpType op) {
    switch (op)
    {
    case OP_CROSSES_ABOVE: return "crosses_above";
    case OP_CROSSES_BELOW: return "crosses_below";
    case OP_GT: return "gt";
    case OP_LT: return "lt";
    default: return "?";
    }
}

void strategy_print(const Strategy* s) {
    printf("Strategy:\n");
    printf("  name: %s\n", s->name);
    printf("  timeframe: %s\n", s->timeframe);
    printf("  side: %s\n", s->side);
    printf("  risk:\n");
    printf("    initial_cash: %.2f\n", s->initial_cash);
    printf("    position_size_pct: %.2f\n", s->position_size_pct);
    printf("    stop_loss_pct: %.4f\n", s->stop_loss_pct);
    printf("    take_profit_pct: %.4f\n", s->take_profit_pct);
    printf("    fee_bps: %.2f, slippage_bps: %.2f\n", s->fee_bps, s->slippage_bps);
    printf("    eod_close: %s\n", s->eod_close ? "true" : "false");

    printf("  indicators (%d):\n", s->indicator_count);
    for (int i = 0; i < s->indicator_count; i++) {
        printf("    %s: %s(%d)\n", s->indicators[i].key, ind_name(s->indicators[i].type), s->indicators[i].period);
    }

    printf("  exit(%d):\n", s->exit_count);
    for (int i = 0; i < s->exit_count; i++) {
        const Condition* c = &s->exit_conds[i];
        if (c->b_is_number) {
            printf("    - %s(a=%s, b=%.4f)\n", op_name(c->op), c->a, c->b_number);
        } else {
            printf("    - %s(a=%s, b=%s)\n", op_name(c->op), c->a, c->b_key);
        }
    }
}