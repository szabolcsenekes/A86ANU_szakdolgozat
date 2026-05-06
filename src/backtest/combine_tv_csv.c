#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <windows.h>

#define MAX_PATH_LEN 1024
#define MAX_LINE_LEN 1024

// ---------- Utils ----------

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

static void symbol_from_filename(const char *filename, char out[16])
{
    out[0] = '\0';
    if (!filename)
        return;

    const char *dot = strrchr(filename, '.');
    size_t len = dot ? (size_t)(dot - filename) : strlen(filename);

    if (len > 15)
        len = 15;
    memcpy(out, filename, len);
    out[len] = '\0';
}

static int is_symbol_wanted(const char *symbol)
{
    const char *wanted[] = {
        "AAPL", "MSFT", "GOOGL" };
    int num_wanted = sizeof(wanted) / sizeof(wanted[0]);

    for (int i = 0; i < num_wanted; i++)
    {
        if (_stricmp(symbol, wanted[i]) == 0)
        {
            return 1;
        }
    }
    return 0;
}

static int epoch_to_timestamp(long long epoch_sec, char out[32])
{
    time_t t = (time_t)epoch_sec;
    struct tm tmv;

    if (gmtime_s(&tmv, &t) != 0)
        return 1;

    snprintf(out, 32, "%04d-%02d-%02d %02d:%02d:%02d",
             tmv.tm_year + 1900,
             tmv.tm_mon + 1,
             tmv.tm_mday,
             tmv.tm_hour,
             tmv.tm_min,
             tmv.tm_sec);

    return 0;
}

static int header_ok(const char *line)
{
    return strcmp(line, "time,open,high,low,close") == 0;
}

static void join_path(char *out, size_t out_sz, const char *dir, const char *file)
{
    snprintf(out, out_sz, "%s\\%s", dir, file);
}

// ---------- Core ----------

static int process_one_file(const char *filepath, const char *filename, FILE *out,
                            int *out_rows_written, int *out_rows_skipped)
{

    FILE *f = fopen(filepath, "rb");
    if (!f)
    {
        fprintf(stderr, "WARN: cannot open '%s'\n", filepath);
        return 1;
    }

    char symbol[16];
    symbol_from_filename(filename, symbol);

    if (symbol[0] == '\0')
    {
        fprintf(stderr, "WARN: bad filename '%s'\n", filename);
        fclose(f);
        return 1;
    }

    char line[MAX_LINE_LEN];

    // header
    if (!fgets(line, sizeof(line), f))
    {
        fclose(f);
        return 1;
    }

    trim_newline(line);
    if (!header_ok(line))
    {
        fprintf(stderr, "WARN: bad header in %s\n", filename);
        fclose(f);
        return 1;
    }

    int written = 0;
    int skipped = 0;

    while (fgets(line, sizeof(line), f))
    {
        trim_newline(line);
        if (line[0] == '\0')
            continue;

        char *fields[5] = {0};
        char *p = line;

        for (int i = 0; i < 5; i++)
        {
            fields[i] = p;
            if (i < 4)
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
        for (int i = 0; i < 5; i++)
        {
            if (!fields[i])
            {
                ok = 0;
                break;
            }
        }
        if (!ok)
        {
            skipped++;
            continue;
        }

        long long epoch = _strtoi64(fields[0], NULL, 10);
        if (epoch <= 0)
        {
            skipped++;
            continue;
        }

        char ts[32];
        if (epoch_to_timestamp(epoch, ts) != 0)
        {
            skipped++;
            continue;
        }

        double open = strtod(fields[1], NULL);
        double high = strtod(fields[2], NULL);
        double low = strtod(fields[3], NULL);
        double close = strtod(fields[4], NULL);

        if (open <= 0 || high <= 0 || low <= 0 || close <= 0)
        {
            skipped++;
            continue;
        }

        fprintf(out, "%s,%s,%.10g,%.10g,%.10g,%.10g,0\n",
                ts, symbol, open, high, low, close);

        written++;
    }

    fclose(f);

    if (out_rows_written)
        *out_rows_written = written;
    if (out_rows_skipped)
        *out_rows_skipped = skipped;

    return 0;
}

// ---------- MAIN ----------

int main(int argc, char **argv)
{
    if (argc != 3 && argc != 4)
    {
        printf("Usage: %s <input_dir> <output.csv> [top_n]\n", argv[0]);
        return 1;
    }

    const char *input_dir = argv[1];
    const char *output_file = argv[2];

    int top_n = 0;
    if (argc == 4)
        top_n = atoi(argv[3]);

    FILE *out = fopen(output_file, "wb");
    if (!out)
    {
        printf("Cannot create output file\n");
        return 1;
    }

    fprintf(out, "timestamp,symbol,open,high,low,close,volume\n");

    char search_path[MAX_PATH_LEN];
    snprintf(search_path, sizeof(search_path), "%s\\*.csv", input_dir);

    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA(search_path, &fd);

    if (h == INVALID_HANDLE_VALUE)
    {
        printf("Cannot open directory\n");
        fclose(out);
        return 1;
    }

    int files_ok = 0;
    int files_skipped_by_filter = 0;
    int files_bad = 0;
    long total_rows = 0;

    do
    {
        const char *name = fd.cFileName;
        if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0)
            continue;

        char symbol[16];
        symbol_from_filename(name, symbol);

        if (top_n > 0 && !is_symbol_wanted(symbol))
        {
            files_skipped_by_filter++;
            continue;
        }

        char fullpath[MAX_PATH_LEN];
        join_path(fullpath, sizeof(fullpath), input_dir, name);

        int written = 0;
        int skipped = 0;

        if (process_one_file(fullpath, name, out, &written, &skipped) == 0)
        {
            printf("OK %-20s rows=%d\n", name, written);
            files_ok++;
            total_rows += written;
        }
        else
        {
            printf("FAIL %-20s\n", name);
            files_bad++;
        }

    } while (FindNextFileA(h, &fd));

    FindClose(h);
    fclose(out);

    printf("\nDONE\n");
    printf("Files Processed (Top 15): %d\n", files_ok);
    printf("Files Filtered out: %d\n", files_skipped_by_filter);
    printf("Total rows in combined file: %ld\n", total_rows);

    return 0;
}