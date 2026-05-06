import tkinter as tk
from tkinter import filedialog, messagebox, ttk
import subprocess
import json
import os
import glob
import threading
from pathlib import Path

import pandas as pd
import matplotlib.pyplot as plt

from matplotlib.backends.backend_tkagg import FigureCanvasTkAgg
from matplotlib.figure import Figure


# -----------------------------
# PROJECT PATHS
# -----------------------------
PLOTTER_DIR = Path(__file__).resolve().parent
PROJECT_DIR = PLOTTER_DIR.parent

DEFAULT_EXE = PROJECT_DIR / "bin" / "ga.exe"
DEFAULT_OUT = PROJECT_DIR / "out" / "ga_runs"
CONFIG_PATH = PROJECT_DIR / "ga_config_gui.json"


# -----------------------------
# FILE BROWSERS
# -----------------------------
def browse_data():
    path = filedialog.askopenfilename(
        initialdir=str(PROJECT_DIR / "data"),
        filetypes=[("CSV files", "*.csv")]
    )
    if path:
        data_var.set(path)


def browse_strategy():
    path = filedialog.askopenfilename(
        initialdir=str(PROJECT_DIR),
        filetypes=[("JSON files", "*.json")]
    )
    if path:
        strategy_var.set(path)


# -----------------------------
# THREAD SAFE UI
# -----------------------------
def set_progress(value, text):
    def update():
        progress["value"] = value
        progress_label.config(text=text)

    root.after(0, update)


def set_button_state(state):
    root.after(0, lambda: run_button.config(state=state))


def show_error(title, msg):
    root.after(0, lambda: messagebox.showerror(title, msg))


# -----------------------------
# LIVE PLOT
# -----------------------------
live_gens = []
live_fitness = []
live_cash = []

fig = Figure(figsize=(8, 4), dpi=100)
ax_live = fig.add_subplot(111)
canvas = None


def init_live_plot():
    global canvas

    ax_live.set_title("GA élő előrehaladás - Final Cash")
    ax_live.set_xlabel("Generáció")
    ax_live.set_ylabel("Final Cash")
    ax_live.grid(True)

    canvas = FigureCanvasTkAgg(fig, master=root)
    canvas.get_tk_widget().grid(
        row=0,
        column=3,
        rowspan=len(fields) + 5,
        sticky="nsew",
        padx=10,
        pady=10
    )


def reset_live_plot():
    def update():
        live_gens.clear()
        live_fitness.clear()
        live_cash.clear()

        ax_live.clear()
        ax_live.set_title("GA élő előrehaladás - Final Cash")
        ax_live.set_xlabel("Generáció")
        ax_live.set_ylabel("Final Cash")
        ax_live.grid(True)

        canvas.draw()

    root.after(0, update)


def update_live_plot(gen, fitness, cash):
    def update():
        live_gens.append(gen)
        live_fitness.append(fitness)
        live_cash.append(cash)

        ax_live.clear()
        ax_live.set_title("GA élő előrehaladás - Final Cash")
        ax_live.set_xlabel("Generáció")
        ax_live.set_ylabel("Final Cash")
        ax_live.grid(True)

        ax_live.plot(
            live_gens,
            live_cash,
            marker="o",
            label="Final Cash"
        )

        ax_live.legend()
        canvas.draw()

    root.after(0, update)


# -----------------------------
# FIND LAST RUN
# -----------------------------
def latest_run_dir(root_folder):
    runs = glob.glob(os.path.join(root_folder, "run_*"))
    return max(runs, key=os.path.getmtime) if runs else None


# -----------------------------
# FINAL PLOTS
# -----------------------------
def plot_results(run_dir):
    if not run_dir:
        messagebox.showerror("Hiba", "Nem található GA futási mappa.")
        return

    progress_path = os.path.join(run_dir, "progress.csv")
    equity_path = os.path.join(run_dir, "equity.csv")

    if not os.path.exists(progress_path):
        messagebox.showerror("Hiba", f"Nem található:\n{progress_path}")
        return

    if not os.path.exists(equity_path):
        messagebox.showerror("Hiba", f"Nem található:\n{equity_path}")
        return

    progress_df = pd.read_csv(progress_path)
    equity_df = pd.read_csv(equity_path)

    x = progress_df["gen"] + 1

    fig1, ax1 = plt.subplots(figsize=(11, 6))

    line1, = ax1.plot(
        x,
        progress_df["best_fitness"],
        marker="o",
        label="Fitness"
    )
    ax1.set_xlabel("Generáció")
    ax1.set_ylabel("Fitness")
    ax1.grid(True)

    ax2 = ax1.twinx()

    line2, = ax2.plot(
        x,
        progress_df["best_final_cash"],
        marker="s",
        linestyle="--",
        label="Final Cash"
    )
    ax2.set_ylabel("Final Cash")

    lines = [line1, line2]
    labels = [line.get_label() for line in lines]
    ax1.legend(lines, labels, loc="upper left")

    plt.title("GA eredmények")
    fig1.tight_layout()
    plt.show()

    plt.figure(figsize=(11, 5))
    plt.plot(equity_df["equity"])
    plt.title("Equity görbe")
    plt.xlabel("Időpont index")
    plt.ylabel("Equity")
    plt.grid(True)
    plt.tight_layout()
    plt.show()


def plot_results_safe(run_dir):
    root.after(0, lambda: plot_results(run_dir))


# -----------------------------
# RUN GA
# -----------------------------
def run_ga():
    set_button_state("disabled")

    try:
        exe = exe_var.get()
        data_path = data_var.get()
        strategy_path = strategy_var.get()
        out_root = out_var.get()

        generations = int(gen_var.get())

        if not os.path.exists(exe):
            show_error("Hiba", f"Nem található az EXE:\n{exe}")
            return

        if not os.path.exists(data_path):
            show_error("Hiba", f"Nem található a CSV:\n{data_path}")
            return

        if not os.path.exists(strategy_path):
            show_error("Hiba", f"Nem található a stratégia JSON:\n{strategy_path}")
            return

        os.makedirs(out_root, exist_ok=True)

        reset_live_plot()

        cfg = {
            "data": data_path,
            "out_root": out_root,
            "strategy_template": strategy_path,

            "population": int(pop_var.get()),
            "generations": generations,
            "elite_keep": int(elite_var.get()),
            "tournament_k": int(tournament_var.get()),
            "mutation_rate": float(mut_var.get()),
            "crossover_rate": float(cross_var.get()),
            "random_seed": int(seed_var.get()),

            "constraints": {
                "timeframe": "15m",
                "side": "long_only",
                "max_positions": int(max_pos_var.get()),
                "position_size_mode": "equal_weight",
                "max_symbol_exposure_pct": float(max_exp_var.get()),
                "min_trade_cash": float(min_trade_var.get())
            },

            "search_space": {
                "indicators.fast.period": {
                    "min": int(fast_min_var.get()),
                    "max": int(fast_max_var.get())
                },
                "indicators.slow.period": {
                    "min": int(slow_min_var.get()),
                    "max": int(slow_max_var.get())
                },
                "risk.stop_loss_pct": {
                    "min": float(sl_min_var.get()),
                    "max": float(sl_max_var.get()),
                    "step": 0.1
                },
                "risk.take_profit_pct": {
                    "min": float(tp_min_var.get()),
                    "max": float(tp_max_var.get()),
                    "step": 0.1
                },
                "risk.cooldown_bars": {
                    "min": 0,
                    "max": 20
                },
                "risk.max_entries_per_day": {
                    "min": 1,
                    "max": 30
                },
                "risk.max_positions": {
                    "min": 1,
                    "max": int(max_pos_var.get())
                },
                "risk.max_symbol_exposure_pct": {
                    "min": 10,
                    "max": float(max_exp_var.get()),
                    "step": 5
                },
                "risk.min_trade_cash": {
                    "min": 0,
                    "max": float(min_trade_var.get()),
                    "step": 50
                },
                "indicators.rsi.period": {
                    "min": 7,
                    "max": 21
                }
            },

            "rules": {
                "force_fast_lt_slow": True
            },

            "fitness": {
                "weights": {
                    "final_cash": 1.0,
                    "gross_pnl": 0.0,
                    "max_drawdown": -0.7,
                    "trades": -0.02
                },
                "penalties": {
                    "min_trades": 30,
                    "min_trades_penalty": 300.0
                }
            }
        }

        with open(CONFIG_PATH, "w", encoding="utf-8") as f:
            json.dump(cfg, f, indent=4)

        root.after(0, lambda: progress.config(maximum=generations))
        set_progress(0, "GA fut...")

        process = subprocess.Popen(
            [exe, "--config", str(CONFIG_PATH)],
            cwd=str(PROJECT_DIR),
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            encoding="utf-8",
            errors="replace"
        )

        for line in process.stdout:
            print(line, end="")

            if line.startswith("GEN "):
                try:
                    part = line.split()[1]
                    current = int(part.split("/")[0])

                    best_fit = float(line.split("best_fit=")[1].split("|")[0].strip())
                    cash = float(line.split("cash=")[1].split("|")[0].strip())

                    set_progress(current, f"{current}/{generations}")
                    update_live_plot(current, best_fit, cash)

                except Exception as e:
                    print("Parse error:", e)

        process.wait()

        if process.returncode != 0:
            show_error("Hiba", "GA futás hiba.")
            return

        set_progress(generations, "GA kész")

        run_dir = latest_run_dir(out_root)
        plot_results_safe(run_dir)

    except ValueError as e:
        show_error("Hiba", f"Hibás szám mező:\n{e}")

    except Exception as e:
        show_error("Hiba", f"Váratlan hiba:\n{e}")

    finally:
        set_button_state("normal")


# -----------------------------
# THREAD
# -----------------------------
def start_thread():
    threading.Thread(target=run_ga, daemon=True).start()


# -----------------------------
# GUI
# -----------------------------
root = tk.Tk()
root.title("GA Backtest GUI")
root.geometry("1400x900")

root.grid_columnconfigure(0, weight=0)
root.grid_columnconfigure(1, weight=1)
root.grid_columnconfigure(3, weight=1)
root.grid_rowconfigure(0, weight=1)


# VARIABLES
exe_var = tk.StringVar(value=str(DEFAULT_EXE))
data_var = tk.StringVar(value=str(PROJECT_DIR / "data" / "processed" / "combined.csv"))
strategy_var = tk.StringVar(value=str(PROJECT_DIR / "strategies" / "templates" / "rsi_reversal_template.json"))
out_var = tk.StringVar(value=str(DEFAULT_OUT))

pop_var = tk.StringVar(value="80")
gen_var = tk.StringVar(value="40")
elite_var = tk.StringVar(value="6")
tournament_var = tk.StringVar(value="4")
mut_var = tk.StringVar(value="0.22")
cross_var = tk.StringVar(value="0.70")
seed_var = tk.StringVar(value="1337")

max_pos_var = tk.StringVar(value="10")
max_exp_var = tk.StringVar(value="50")
min_trade_var = tk.StringVar(value="50")

fast_min_var = tk.StringVar(value="3")
fast_max_var = tk.StringVar(value="20")
slow_min_var = tk.StringVar(value="20")
slow_max_var = tk.StringVar(value="120")

sl_min_var = tk.StringVar(value="0.3")
sl_max_var = tk.StringVar(value="1.5")

tp_min_var = tk.StringVar(value="1.0")
tp_max_var = tk.StringVar(value="4.0")


fields = [
    ("GA exe", exe_var),
    ("Data CSV", data_var),
    ("Strategy template", strategy_var),
    ("Out root", out_var),
    ("Population", pop_var),
    ("Generations", gen_var),
    ("Elite keep", elite_var),
    ("Tournament k", tournament_var),
    ("Mutation rate", mut_var),
    ("Crossover rate", cross_var),
    ("Seed", seed_var),
    ("Max positions", max_pos_var),
    ("Max symbol exposure %", max_exp_var),
    ("Min trade cash", min_trade_var),
    ("Fast min", fast_min_var),
    ("Fast max", fast_max_var),
    ("Slow min", slow_min_var),
    ("Slow max", slow_max_var),
    ("SL min", sl_min_var),
    ("SL max", sl_max_var),
    ("TP min", tp_min_var),
    ("TP max", tp_max_var),
]


for i, (label, var) in enumerate(fields):
    tk.Label(root, text=label).grid(row=i, column=0, sticky="w", padx=5, pady=2)
    tk.Entry(root, textvariable=var, width=60).grid(row=i, column=1, padx=5, sticky="ew")


tk.Button(root, text="CSV", command=browse_data).grid(row=1, column=2, padx=5)
tk.Button(root, text="Strategy", command=browse_strategy).grid(row=2, column=2, padx=5)

run_button = tk.Button(root, text="Futtatás", command=start_thread)
run_button.grid(row=len(fields), column=0, columnspan=3, pady=10)

progress = ttk.Progressbar(root, length=600)
progress.grid(row=len(fields) + 1, column=0, columnspan=3, padx=5, pady=5, sticky="ew")

progress_label = tk.Label(root, text="Kész")
progress_label.grid(row=len(fields) + 2, column=0, columnspan=3)

init_live_plot()

root.mainloop()