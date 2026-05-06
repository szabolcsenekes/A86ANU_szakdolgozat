#include "csv.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <time.h>

static void fill_day_from_ts(Bar *b)
{
    strncpy(b->day, b->timestamp, 10);
    b->day[10] = '\0';
}

static int epoch_to_timestamp(long long epoch_sec, char out[TS_LEN])
{
    time_t t = (time_t)epoch_sec;
    struct tm tmv;

#if defined(_WIN32)
    if (gmtime_s(&tmv, &t) != 0)
        return 1;
#else
    if (!gmtime_r(&t, &tmv))
        return 1;
#endif

    snprintf(out, 20, "%04d-%02d-%02d %02d:%02d:%02d",
             tmv.tm_year + 1900,
             tmv.tm_mon + 1,
             tmv.tm_mday,
             tmv.tm_hour,
             tmv.tm_min,
             tmv.tm_sec);

    return 0;
}

static int bar_cmp_ts_symbol(const void *pa, const void *pb)
{
    const Bar *a = (const Bar *)pa;
    const Bar *b = (const Bar *)pb;

    int c = strcmp(a->timestamp, b->timestamp);
    if (c != 0)
        return c;
    return strcmp(a->symbol, b->symbol);
}

static void trim_newline(char *s)
{
    if (!s)
        return;
    size_t n = strlen(s);
    while (n > 0 && (s[n - 1] == '\n' || s[n - 1] == '\r'))
    {
        s[n - 1] = '\0';
        n--;
    }
}

static int header_ok(const char *line)
{
    return strcmp(line, "time,symbol,open,high,low,close") == 0;
}

int csv_load_ohlcv(const char *filepath, BarArray *out_bars)
{
    if (!filepath || !out_bars)
        return 1;

    bars_init(out_bars);

    FILE *f = fopen(filepath, "rb");
    if (!f)
    {
        fprintf(stderr, "csv_load_ohlcv: cannot open '%s' : %s\n", filepath, strerror(errno));
        return 1;
    }

    char line[512];

    if (!fgets(line, sizeof(line), f))
    {
        fprintf(stderr, "csv_load_ohlcv: empty file\n");
        fclose(f);
        return 1;
    }

    trim_newline(line);
    if (!header_ok(line))
    {
        fprintf(stderr, "csv_load_ohlcv: invalid header\n");
        fprintf(stderr, "Expected: time,symbol,open,high,low,close\n");
        fprintf(stderr, "Got:      %s\n", line);
        fclose(f);
        return 1;
    }

    while (fgets(line, sizeof(line), f))
    {
        trim_newline(line);
        if (line[0] == '\0')
            continue;

        char *fields[6] = {0};
        char *p = line;

        for (int i = 0; i < 6; i++)
        {
            fields[i] = p;
            if (i < 5)
            {
                char *c = strchr(p, ',');
                if (!c)
                {
                    fields[i] = NULL;
                    break;
                }
                *c = '\0';
                p = c + 1;
            }
        }

        int ok = 1;
        for (int i = 0; i < 6; i++)
        {
            if (!fields[i])
            {
                ok = 0;
                break;
            }
        }
        if (!ok)
            continue;

        Bar b;
        memset(&b, 0, sizeof(b));

        long long epoch = strtoll(fields[0], NULL, 10);
        if (epoch <= 0)
            continue;

        b.epoch = epoch;
        b.day_id = epoch / 86400;

        if (epoch_to_timestamp(epoch, b.timestamp) != 0)
            continue;

        snprintf(b.symbol, sizeof(b.symbol), "%.15s", fields[1]);
        fill_day_from_ts(&b);

        b.open = strtod(fields[2], NULL);
        b.high = strtod(fields[3], NULL);
        b.low = strtod(fields[4], NULL);
        b.close = strtod(fields[5], NULL);
        b.volume = 0.0;

        if (b.symbol[0] == '\0')
            continue;
        if (b.open <= 0 || b.high <= 0 || b.low <= 0 || b.close <= 0)
            continue;
        if (b.high < b.open || b.high < b.close)
            continue;
        if (b.low > b.open || b.low > b.close)
            continue;
        if (b.low > b.high)
            continue;

        if (bars_push(out_bars, &b) != 0)
        {
            fprintf(stderr, "csv_load_ohlcv: out of memory\n");
            bars_free(out_bars);
            fclose(f);
            return 1;
        }
    }

    fclose(f);

    if (out_bars->size < 10)
    {
        fprintf(stderr, "csv_load_ohlcv: too few rows loaded (%zu)\n", out_bars->size);
        bars_free(out_bars);
        return 1;
    }

    return 0;
}

int csv_load_ohlcv_combined(const char *path, BarArray *out)
{
    if (!path || !out)
        return 1;

    FILE *f = fopen(path, "rb");
    if (!f)
    {
        fprintf(stderr, "csv_load_ohlcv_combined: cannot open '%s'\n", path);
        return 2;
    }

    bars_init(out);

    char line[2048];

    if (!fgets(line, sizeof(line), f))
    {
        fclose(f);
        return 3;
    }
    trim_newline(line);

    while (fgets(line, sizeof(line), f))
    {
        trim_newline(line);
        if (line[0] == '\0')
            continue;

        char *p = line;

        char *ts = strtok(p, ",");
        char *sym = strtok(NULL, ",");
        char *open = strtok(NULL, ",");
        char *high = strtok(NULL, ",");
        char *low = strtok(NULL, ",");
        char *close = strtok(NULL, ",");

        if (!ts || !sym || !open || !high || !low || !close)
        {
            continue;
        }

        Bar b;
        memset(&b, 0, sizeof(b));

        snprintf(b.timestamp, sizeof(b.timestamp), "%.31s", ts);
        snprintf(b.symbol, sizeof(b.symbol), "%.15s", sym);

        fill_day_from_ts(&b);

        b.open = strtod(open, NULL);
        b.high = strtod(high, NULL);
        b.low = strtod(low, NULL);
        b.close = strtod(close, NULL);
        b.volume = 0.0;

        if (bars_push(out, &b) != 0)
        {
            fprintf(stderr, "csv_load_ohlcv_combined: out of memory\n");
            bars_free(out);
            fclose(f);
            return 4;
        }
    }

    fclose(f);

    if (out->size > 1)
    {
        qsort(out->data, out->size, sizeof(Bar), bar_cmp_ts_symbol);
    }

    return 0;
}

int csv_is_combined_file(const char *path, int *out_is_combined)
{
    if (!path || !out_is_combined)
        return 1;
    *out_is_combined = 0;

    FILE *f = fopen(path, "rb");
    if (!f)
        return 2;

    char line[1024];
    if (!fgets(line, sizeof(line), f))
    {
        fclose(f);
        return 3;
    }
    trim_newline(line);
    fclose(f);

    if (strstr(line, "symbol") != NULL &&
        strcmp(line, "time,symbol,open,high,low,close") != 0)
    {
        *out_is_combined = 1;
    }

    return 0;
}