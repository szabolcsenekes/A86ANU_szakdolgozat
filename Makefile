# Simple Makefile for the backtest project (C11)

# First step: make
# Second step: make ga
# Third step: run python code

CC ?= gcc
CFLAGS ?= -O2 -std=c11 -Wall -Wextra -pedantic -Iinclude -DJSMN_PARENT_LINKS
LDFLAGS ?=
LDLIBS ?= -lm

SRC_DIR := src/backtest
GA_DIR := src/ga
BIN_DIR := bin

INPUT_DIR := data/raw

BACKTEST := .\$(BIN_DIR)\backtest.exe
JSON2CSV := .\$(BIN_DIR)\json2csv.exe
GA := .\$(BIN_DIR)\ga.exe
COMBINE := .\$(BIN_DIR)\combine_tv_csv.exe

# -------------------------------------------------
# Source files
# -------------------------------------------------

BACKTEST_SRCS := \
	$(SRC_DIR)/main.c \
	$(SRC_DIR)/csv.c \
	$(SRC_DIR)/strategy.c \
	$(SRC_DIR)/indicators.c \
	$(SRC_DIR)/jsmn_impl.c \
	$(SRC_DIR)/report.c \
	$(SRC_DIR)/universe.c \
	$(SRC_DIR)/bars.c \
	$(SRC_DIR)/backtest.c \
	$(SRC_DIR)/backtest_portfolio.c

BACKTEST_OBJS := $(patsubst $(SRC_DIR)/%.c,$(SRC_DIR)/%.o,$(BACKTEST_SRCS))

JSON2CSV_SRCS := \
	$(SRC_DIR)/json2csv.c

JSON2CSV_OBJS := $(patsubst $(SRC_DIR)/%.c,$(SRC_DIR)/%.json2csv.o,$(JSON2CSV_SRCS))

COMBINE_SRCS := \
	$(SRC_DIR)/combine_tv_csv.c

COMBINE_OBJS := $(patsubst $(SRC_DIR)/%.c,$(SRC_DIR)/%.combine.o,$(COMBINE_SRCS))

GA_LOCAL_SRCS := \
	$(GA_DIR)/ga_main.c \
	$(GA_DIR)/ga.c \
	$(GA_DIR)/ga_config.c

GA_SRCS := \
	$(GA_LOCAL_SRCS) \
	$(SRC_DIR)/csv.c \
	$(SRC_DIR)/strategy.c \
	$(SRC_DIR)/indicators.c \
	$(SRC_DIR)/jsmn_impl.c \
	$(SRC_DIR)/report.c \
	$(SRC_DIR)/universe.c \
	$(SRC_DIR)/bars.c \
	$(SRC_DIR)/backtest_portfolio.c

GA_OBJS := \
	$(patsubst $(GA_DIR)/%.c,$(GA_DIR)/%.ga.o,$(GA_LOCAL_SRCS)) \
	$(patsubst $(SRC_DIR)/%.c,$(SRC_DIR)/%.ga.o,$(filter $(SRC_DIR)/%,$(GA_SRCS)))

# -------------------------------------------------
# Targets
# -------------------------------------------------

.PHONY: all dirs clean run json2csv ga combine

all: dirs $(BACKTEST)

dirs:
	@if not exist "$(BIN_DIR)" mkdir "$(BIN_DIR)"

# -------------------------------------------------
# Backtest
# -------------------------------------------------

$(BACKTEST): $(BACKTEST_OBJS)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $^ $(LDLIBS)

$(SRC_DIR)/%.o: $(SRC_DIR)/%.c
	$(CC) $(CFLAGS) -c $< -o $@

# -------------------------------------------------
# json2csv
# -------------------------------------------------

json2csv: dirs $(JSON2CSV)

$(JSON2CSV): $(JSON2CSV_OBJS)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $^ $(LDLIBS)

$(SRC_DIR)/%.json2csv.o: $(SRC_DIR)/%.c
	$(CC) $(CFLAGS) -c $< -o $@

# -------------------------------------------------
# combine
# make combine
# make combine TOP=15
# make combine TOP=7
# -------------------------------------------------

combine: dirs $(COMBINE)
	@echo Combining CSV files...
ifeq ($(TOP),)
	$(COMBINE) "$(INPUT_DIR)" "data/processed/combined.csv"
else
	$(COMBINE) "$(INPUT_DIR)" "data/processed/combined_top$(TOP).csv" $(TOP)
endif
	@echo Done.

$(COMBINE): $(COMBINE_OBJS)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $^ $(LDLIBS)

$(SRC_DIR)/%.combine.o: $(SRC_DIR)/%.c
	$(CC) $(CFLAGS) -c $< -o $@

# -------------------------------------------------
# GA
# -------------------------------------------------

ga: dirs $(GA)

$(GA): $(GA_OBJS)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $^ $(LDLIBS)

$(SRC_DIR)/%.ga.o: $(SRC_DIR)/%.c
	$(CC) $(CFLAGS) -c $< -o $@

$(GA_DIR)/%.ga.o: $(GA_DIR)/%.c
	$(CC) $(CFLAGS) -c $< -o $@

# -------------------------------------------------
# Helpers
# -------------------------------------------------

run: all
	@echo Running backtest...
	$(BACKTEST) --data "$(DATA)" --strategy "$(STRAT)" --out out/test_run

convert: json2csv
	@echo Converting JSON to CSV...
	$(JSON2CSV) "$(IN)" "$(OUT)"

# -------------------------------------------------
# Clean
# -------------------------------------------------

clean:
	-@if exist "$(BIN_DIR)" rmdir /s /q "$(BIN_DIR)"
	-@if exist "$(SRC_DIR)" del /q "$(SRC_DIR)\*.o" 2>nul
	-@if exist "$(SRC_DIR)" del /q "$(SRC_DIR)\*.json2csv.o" 2>nul
	-@if exist "$(SRC_DIR)" del /q "$(SRC_DIR)\*.combine.o" 2>nul
	-@if exist "$(SRC_DIR)" del /q "$(SRC_DIR)\*.ga.o" 2>nul
	-@if exist "$(GA_DIR)" del /q "$(GA_DIR)\*.ga.o" 2>nul