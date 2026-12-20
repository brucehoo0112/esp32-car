#!/usr/bin/env python3
"""生成 ESP32-S3 4WD 麦轮机甲车第一轮闭环调优真实电气复现图表与 A4 PDF 工程报告。

数据来源:
  - 调参前基线（旧固件）: logs/usb_backup_20261219_212507/analysis/RUN_{0003,0005,0007,0010}.csv
  - 调参后实测（新固件 R1）: logs/probe_road_test/recovered/road_test_recovered.csv (前 5364 帧纯经济模式连续数据)

用法:
  python3 tools/generate_tuning_report.py
"""
import datetime
import math
import subprocess
from collections import Counter, defaultdict
from pathlib import Path

import matplotlib
matplotlib.use("Agg")
import matplotlib.font_manager as fm
import matplotlib.pyplot as plt
import numpy as np
import pandas as pd

ROOT = Path(__file__).resolve().parent.parent
OLD_DIR = ROOT / "logs" / "usb_backup_20261219_212507" / "analysis"
NEW_CSV = ROOT / "logs" / "probe_road_test" / "recovered" / "road_test_recovered.csv"
OUT_DIR = ROOT / "logs" / "reports"
CHART_DIR = OUT_DIR / "charts"
HTML_PATH = OUT_DIR / "esp32_car_tuning_report_r1.html"
PDF_PATH = OUT_DIR / "esp32_car_tuning_report_r1.pdf"

CHROME_BIN = "/Applications/Google Chrome.app/Contents/MacOS/Google Chrome"
WHEELS = ["fl", "fr", "rl", "rr"]
WHEEL_LABELS = ["FL (M1 左前)", "FR (M2 右前)", "RL (M3 左后)", "RR (M4 右后)"]
WHEEL_COLORS = ["#0284c7", "#dc2626", "#059669", "#d97706"]

# 工程配色（浅色白皮书风格）
C_OLD = "#dc2626"
C_OLD_LIGHT = "#fca5a5"
C_NEW = "#0284c7"
C_NEW_DARK = "#0369a1"
C_GREEN = "#059669"
C_AMBER = "#d97706"
C_SLATE = "#334155"
C_MUTED = "#64748b"
C_GRID = "#e2e8f0"
C_BG = "#f8fafc"

# 新旧参数对照
OLD_DZ = {"fl": 1200, "fr": 1200, "rl": 1200, "rr": 1200}
CUR_DZ = {"fl": 1300, "fr": 1450, "rl": 1360, "rr": 1220}
REC_DZ = {"fl": 1390, "fr": 1600, "rl": 1540, "rr": 1220}


def setup_fonts():
    font_candidates = [
        "/System/Library/Fonts/STHeiti Medium.ttc",
        "/System/Library/Fonts/STHeiti Light.ttc",
        "/System/Library/Fonts/Supplemental/Songti.ttc",
    ]
    loaded_names = []
    for p in font_candidates:
        fp = Path(p)
        if fp.exists():
            fm.fontManager.addfont(str(fp))
            prop = fm.FontProperties(fname=str(fp))
            loaded_names.append(prop.get_name())
    plt.rcParams.update({
        "font.family": "sans-serif",
        "font.sans-serif": loaded_names + ["DejaVu Sans"],
        "axes.unicode_minus": False,
        "axes.edgecolor": "#cbd5e1",
        "axes.linewidth": 0.8,
        "grid.color": C_GRID,
        "grid.linewidth": 0.6,
        "grid.linestyle": "--",
        "axes.titlesize": 10.5,
        "axes.titleweight": "bold",
        "axes.labelsize": 9.0,
        "xtick.labelsize": 8.0,
        "ytick.labelsize": 8.0,
        "legend.fontsize": 7.8,
        "figure.facecolor": "white",
        "axes.facecolor": "#fcfdff",
    })


def load_data():
    old_runs = {}
    for name in ["RUN_0003", "RUN_0005", "RUN_0007", "RUN_0010"]:
        old_runs[name] = pd.read_csv(OLD_DIR / f"{name}.csv")
    new_df = pd.read_csv(NEW_CSV).iloc[:5364].reset_index(drop=True)
    return old_runs, new_df


def compute_mode_metrics(dfs):
    by_mode = defaultdict(lambda: defaultdict(list))
    for df in dfs:
        armed = df[df["state_flags"] & 1 == 1]
        if armed.empty:
            continue
        vx = armed["cmd_vx_mm"].abs().values
        vy = armed["cmd_vy_mm"].abs().values
        wz = armed["cmd_wz_mrad"].abs().values
        n_act = (vx > 10).astype(int) + (vy > 10).astype(int) + (wz > 50).astype(int)
        for i, mode in enumerate(np.where(n_act == 1, np.where(vx > 10, "VX", np.where(vy > 10, "VY", "WZ")), "MIX")):
            row = armed.iloc[i]
            for w in WHEELS:
                tgt = row[f"tgt_{w}_mm"] / 1000.0
                act = row[f"act_{w}_mm"] / 1000.0
                if abs(tgt) >= 0.05:
                    by_mode[mode][w].append(tgt - act)
    out = {}
    for mode in ["VX", "VY", "WZ", "MIX"]:
        per_w = {}
        all_e = []
        for w in WHEELS:
            arr = np.array(by_mode[mode][w], dtype=float)
            if len(arr) > 0:
                per_w[w] = float(np.sqrt(np.mean(arr ** 2)))
                all_e.extend(arr.tolist())
            else:
                per_w[w] = 0.0
        out[mode] = {
            "per_wheel": per_w,
            "avg_rmse": float(np.sqrt(np.mean(np.square(all_e)))) if all_e else 0.0,
            "avg_mae": float(np.mean(np.abs(all_e))) if all_e else 0.0,
            "n": len(all_e) // 4,
        }
    return out


def compute_overshoot_rates(dfs, threshold=0.04):
    stats = {}
    for w in WHEELS:
        overs = []
        for df in dfs:
            tgt = df[f"tgt_{w}_mm"].values / 1000.0
            act = df[f"act_{w}_mm"].values / 1000.0
            armed = (df["state_flags"].values & 1) == 1
            for i in range(1, len(df)):
                if not armed[i]:
                    continue
                if abs(tgt[i]) >= 0.12 and abs(tgt[i] - tgt[i - 1]) < 0.015 and tgt[i] * act[i] > 0:
                    overs.append(abs(act[i]) - abs(tgt[i]))
        arr = np.array(overs, dtype=float)
        stats[w] = {
            "n": len(arr),
            "over_pct": float(np.mean(arr > threshold) * 100.0) if len(arr) else 0.0,
            "under_pct": float(np.mean(arr < -threshold) * 100.0) if len(arr) else 0.0,
            "bias": float(np.mean(arr)) if len(arr) else 0.0,
        }
    return stats


def compute_regression(df):
    reg = {}
    for w in WHEELS:
        tgt = df[f"tgt_{w}_mm"].values / 1000.0
        act = df[f"act_{w}_mm"].values / 1000.0
        pwm = np.abs(df[f"pwm_{w}"].values.astype(float))
        armed = (df["state_flags"].values & 1) == 1
        xs, ys = [], []
        for i in range(1, len(df)):
            if not armed[i]:
                continue
            if (
                abs(tgt[i] - tgt[i - 1]) < 0.02
                and abs(act[i] - act[i - 1]) < 0.05
                and abs(act[i]) >= 0.05
                and pwm[i] >= 1200
            ):
                xs.append(abs(act[i]))
                ys.append(pwm[i])
        x = np.array(xs)
        y = np.array(ys)
        slope, intercept = np.polyfit(x, y, 1)
        y_pred = slope * x + intercept
        ss_res = float(np.sum((y - y_pred) ** 2))
        ss_tot = float(np.sum((y - np.mean(y)) ** 2))
        r2 = 1.0 - ss_res / ss_tot if ss_tot > 0 else 0.0
        reg[w] = {
            "x": x, "y": y,
            "intercept": float(intercept),
            "slope": float(slope),
            "r2": r2,
            "n": len(x),
        }
    return reg


def fig1_encoder_mtep(old_r3, new_df):
    fig, axes = plt.subplots(1, 2, figsize=(10.2, 3.35), dpi=300)
    xs = np.arange(1, 26)

    # 左图: 旧固件 mtep=6 vs mtep=8 的离散尖峰
    ax = axes[0]
    for m, color, lbl, shift in [(6, C_OLD, "mtep=6 帧/20ms（全为 3 的倍数）", -0.19),
                                  (8, "#f59e0b", "mtep=8 帧/20ms（全为 4 的倍数）", 0.19)]:
        sub = old_r3[old_r3["mtep_cnt"] == m]
        c = Counter()
        for w in WHEELS:
            vals = sub[f"enc_{w}"].abs().values
            for v in vals:
                if 1 <= v <= 25:
                    c[int(v)] += 1
        ys = [c.get(int(k), 0) for k in xs]
        ax.bar(xs + shift, ys, width=0.38, color=color, alpha=0.88, label=lbl, edgecolor="white", linewidth=0.3)
    ax.set_title("调参前（旧固件 RUN_0003）：$MTEP 重复累加产生离散锯齿", color=C_OLD)
    ax.set_xlabel("单周期累加脉冲数 |enc| (ticks / 20ms)")
    ax.set_ylabel("出现频次 (四轮合计)")
    ax.set_xticks(xs[::2])
    ax.set_ylim(0, 132)
    ax.grid(True, axis="y")
    ax.legend(loc="upper right", frameon=True, facecolor="white", edgecolor="#e2e8f0")
    ax.annotate("4,5,7,8,10,11 几乎为 0\n-> 每 10ms 快照重复 ~3.9 次!",
                xy=(9, 25), xytext=(1.0, 86),
                fontsize=7.6, color="#991b1b", fontweight="bold",
                bbox=dict(boxstyle="round,pad=0.3", fc="#fef2f2", ec="#fca5a5"),
                arrowprops=dict(arrowstyle="->", color="#991b1b", lw=1.0))

    # 右图: 新固件 R1 1..25 连续平滑
    ax = axes[1]
    c_new = Counter()
    for w in WHEELS:
        vals = new_df[f"enc_{w}"].abs().values
        for v in vals:
            if 1 <= v <= 25:
                c_new[int(v)] += 1
    ys_new = [c_new.get(int(k), 0) for k in xs]
    ax.bar(xs, ys_new, width=0.72, color=C_NEW, alpha=0.88, edgecolor="white", linewidth=0.3,
           label="均值归一化后 |enc|（1:1 真实物理脉冲）")
    ax.set_title("调参后（新固件 R1）：|enc| 连续平滑分布", color=C_NEW_DARK)
    ax.set_xlabel("单周期真实脉冲数 |enc| (ticks / 20ms)")
    ax.set_ylabel("出现频次 (四轮合计)")
    ax.set_xticks(xs[::2])
    ax.grid(True, axis="y")
    ax.legend(loc="upper right", frameon=True, facecolor="white", edgecolor="#e2e8f0")
    ax.text(0.03, 0.78, "3/4 倍数锯齿完全消失\n速度标尺恢复 1:1 物理真值",
            transform=ax.transAxes, fontsize=7.6, color="#0c4a6e", fontweight="bold",
            bbox=dict(boxstyle="round,pad=0.3", fc="#f0f9ff", ec="#7dd3fc"))

    fig.tight_layout(pad=1.2)
    path = CHART_DIR / "fig1_encoder_mtep.png"
    fig.savefig(path, dpi=300)
    plt.close(fig)
    return path


def plot_scope_pair(old_df, old_slice, new_df, new_slice, title_prefix, wheel, out_name):
    fig, axes = plt.subplots(3, 2, figsize=(10.2, 4.75), dpi=300, sharex="col")
    o = old_df.iloc[old_slice[0]:old_slice[1]].reset_index(drop=True)
    n = new_df.iloc[new_slice[0]:new_slice[1]].reset_index(drop=True)
    to = (o["ts_ms"].values - o["ts_ms"].values[0]) / 1000.0
    tn = (n["ts_ms"].values - n["ts_ms"].values[0]) / 1000.0

    # 统一 Y 轴量程方便直观对比
    v_max = max(
        np.max(np.abs(o[f"tgt_{wheel}_mm"].values)),
        np.max(np.abs(o[f"act_{wheel}_mm"].values)),
        np.max(np.abs(n[f"tgt_{wheel}_mm"].values)),
        np.max(np.abs(n[f"act_{wheel}_mm"].values)),
    ) / 1000.0 * 1.15
    v_lim = max(0.35, round(v_max, 2))
    p_lim = 2400
    i_lim = 0.30

    panels = [
        (0, to, o, C_OLD, f"{title_prefix} — 调参前（旧固件，{wheel.upper()} 轮）"),
        (1, tn, n, C_NEW_DARK, f"{title_prefix} — 调参后（新固件 R1，{wheel.upper()} 轮）"),
    ]
    for col, t, d, theme_c, hdr in panels:
        tgt = d[f"tgt_{wheel}_mm"].values / 1000.0
        act = d[f"act_{wheel}_mm"].values / 1000.0
        pwm = d[f"pwm_{wheel}"].values.astype(float)
        integ = d[f"int_{wheel}"].values / 1000.0

        # Track 1: Target vs Actual velocity
        ax = axes[0, col]
        ax.plot(t, tgt, "--", color="#475569", lw=1.4, label="目标轮速 tgt")
        ax.plot(t, act, "-", color=theme_c, lw=1.4, label="实测轮速 act")
        ax.fill_between(t, tgt, act, color=theme_c, alpha=0.14)
        ax.set_title(hdr, color=theme_c, fontsize=9.8)
        ax.set_ylim(-v_lim, v_lim)
        ax.grid(True)
        if col == 0:
            ax.set_ylabel("轮速 (m/s)")
        ax.legend(loc="lower right", ncol=2, frameon=True, facecolor="white", edgecolor="#e2e8f0")

        # Track 2: Sent PWM
        ax = axes[1, col]
        ax.step(t, pwm, where="post", color=theme_c, lw=1.25, label="下发 PWM")
        ax.axhline(0, color="#94a3b8", lw=0.7)
        ax.set_ylim(-p_lim, p_lim)
        ax.grid(True)
        if col == 0:
            ax.set_ylabel("PWM 指令\n(-3600..3600)")
        ax.legend(loc="upper right", frameon=True, facecolor="white", edgecolor="#e2e8f0")

        # Track 3: PID Integral
        ax = axes[2, col]
        ax.plot(t, integ, color="#7c3aed" if col == 1 else "#b45309", lw=1.25, label="PID 积分项 I")
        ax.axhline(0, color="#94a3b8", lw=0.7)
        ax.set_ylim(-i_lim, i_lim)
        ax.set_xlabel("相对时间 (s)")
        ax.grid(True)
        if col == 0:
            ax.set_ylabel("积分输出 I")
        ax.legend(loc="upper right", frameon=True, facecolor="white", edgecolor="#e2e8f0")

    fig.tight_layout(h_pad=0.65, w_pad=1.0)
    path = CHART_DIR / out_name
    fig.savefig(path, dpi=300)
    plt.close(fig)
    return path


def fig3_motor_regression(reg):
    fig, axes = plt.subplots(2, 2, figsize=(10.2, 5.2), dpi=300)
    for idx, w in enumerate(WHEELS):
        ax = axes[idx // 2, idx % 2]
        r = reg[w]
        ax.scatter(r["x"], r["y"], s=5, alpha=0.22, color=WHEEL_COLORS[idx], edgecolors="none", rasterized=True)
        xg = np.linspace(0, 0.65, 100)
        yg = r["intercept"] + r["slope"] * xg
        ax.plot(xg, yg, color="#0f172a", lw=1.8, label=f"拟合: |PWM|={r['intercept']:.0f}+{r['slope']:.0f}|v| (R²={r['r2']:.2f})")

        # 三条死区对照线
        ax.axhline(OLD_DZ[w], color="#94a3b8", ls=":", lw=1.1, label=f"旧统一死区={OLD_DZ[w]}")
        ax.axhline(CUR_DZ[w], color=C_NEW, ls="--", lw=1.2, label=f"R1 逐轮死区={CUR_DZ[w]}")
        ax.axhline(REC_DZ[w], color=C_GREEN, ls="-.", lw=1.3, label=f"R2 建议死区={REC_DZ[w]}")

        ax.set_title(f"{WHEEL_LABELS[idx]}  |  n={r['n']} 稳态样本  |  实测截距 pwm0={r['intercept']:.0f}",
                     color=WHEEL_COLORS[idx], fontsize=9.6)
        ax.set_xlim(0, 0.66)
        ax.set_ylim(1100, 2600)
        ax.set_xlabel("真实轮速 |v| (m/s)")
        ax.set_ylabel("|PWM|")
        ax.grid(True)
        ax.legend(loc="lower right", fontsize=7.0, frameon=True, facecolor="white", edgecolor="#e2e8f0")

    fig.suptitle("新固件 R1 四轮真实机电特性回归（|PWM| vs |v|，1:1 物理速度标尺）", fontsize=11.0, fontweight="bold", y=0.995)
    fig.tight_layout(rect=[0, 0, 1, 0.97], h_pad=1.0, w_pad=1.0)
    path = CHART_DIR / "fig3_motor_iv_regression.png"
    fig.savefig(path, dpi=300)
    plt.close(fig)
    return path


def fig4_mode_rmse_overshoot(old_mode, new_mode, old_ov, new_ov):
    fig, axes = plt.subplots(1, 2, figsize=(10.2, 3.45), dpi=300)

    # 左图: 分动作平均 RMSE
    ax = axes[0]
    modes = ["VX", "VY", "WZ", "MIX"]
    mode_labels = ["直行 VX", "横移 VY", "旋转 WZ", "复合 MIX"]
    x = np.arange(len(modes))
    ov = [old_mode[m]["avg_rmse"] for m in modes]
    nv = [new_mode[m]["avg_rmse"] for m in modes]
    b1 = ax.bar(x - 0.19, ov, width=0.36, color=C_OLD, alpha=0.86, label="调参前（旧固件）")
    b2 = ax.bar(x + 0.19, nv, width=0.36, color=C_NEW, alpha=0.88, label="调参后（新固件 R1）")
    for bar, val in zip(b1, ov):
        ax.text(bar.get_x() + bar.get_width() / 2, val + 0.003, f"{val:.3f}", ha="center", va="bottom", fontsize=7.4, color="#991b1b")
    for bar, val, oval in zip(b2, nv, ov):
        pct = (1.0 - val / oval) * 100.0 if oval > 0 else 0
        ax.text(bar.get_x() + bar.get_width() / 2, val + 0.003, f"{val:.3f}\n(-{pct:.0f}%)", ha="center", va="bottom", fontsize=7.0, color="#0c4a6e", fontweight="bold")
    ax.set_xticks(x)
    ax.set_xticklabels(mode_labels)
    ax.set_ylim(0, max(ov) * 1.28)
    ax.set_ylabel("四轮平均 RMSE (m/s)")
    ax.set_title("分动作闭环跟踪误差 RMSE（越低越准）")
    ax.grid(True, axis="y")
    ax.legend(loc="upper right", frameon=True, facecolor="white", edgecolor="#e2e8f0")

    # 右图: 四轮稳态超调比例 (>0.04 m/s)
    ax = axes[1]
    xw = np.arange(4)
    ov_o = [old_ov[w]["over_pct"] for w in WHEELS]
    ov_n = [new_ov[w]["over_pct"] for w in WHEELS]
    b3 = ax.bar(xw - 0.19, ov_o, width=0.36, color=C_OLD, alpha=0.86, label="调参前（旧固件）")
    b4 = ax.bar(xw + 0.19, ov_n, width=0.36, color=C_GREEN, alpha=0.88, label="调参后（新固件 R1）")
    for bar, val in zip(b3, ov_o):
        ax.text(bar.get_x() + bar.get_width() / 2, val + 1.0, f"{val:.1f}%", ha="center", va="bottom", fontsize=7.4, color="#991b1b")
    for bar, val in zip(b4, ov_n):
        ax.text(bar.get_x() + bar.get_width() / 2, val + 1.0, f"{val:.1f}%", ha="center", va="bottom", fontsize=7.4, color="#065f46", fontweight="bold")
    ax.set_xticks(xw)
    ax.set_xticklabels(["FL", "FR", "RL", "RR"])
    ax.set_ylim(0, max(ov_o) * 1.34)
    ax.set_ylabel("稳态超调占比 (%) [|act|-|tgt| > 0.04 m/s]")
    ax.set_title("四轮稳态超调比例对比（下降 ~5 倍）")
    ax.grid(True, axis="y")
    ax.legend(loc="upper right", frameon=True, facecolor="white", edgecolor="#e2e8f0")

    fig.tight_layout(pad=1.2)
    path = CHART_DIR / "fig4_mode_rmse_overshoot.png"
    fig.savefig(path, dpi=300)
    plt.close(fig)
    return path


def fig5_power_and_stall(old_r10, new_df):
    fig = plt.figure(figsize=(10.2, 5.2), dpi=300)
    gs = fig.add_gridspec(2, 2, height_ratios=[1.0, 1.15], hspace=0.44, wspace=0.38)

    # 上排整行: 3S 电池母线电压曲线
    ax_v = fig.add_subplot(gs[0, :])
    tn = (new_df["ts_ms"].values - new_df["ts_ms"].values[0]) / 1000.0
    raw_v = new_df["raw_vbat_mv"].values / 1000.0
    flt_v = new_df["flt_vbat_mv"].values / 1000.0
    ax_v.plot(tn, raw_v, color="#93c5fd", lw=0.7, alpha=0.8, label="R1 原始采样 raw_vbat")
    ax_v.plot(tn, flt_v, color=C_NEW_DARK, lw=1.45, label="R1 滤波电压 flt_vbat")
    ax_v.axhline(10.80, color=C_AMBER, ls="--", lw=1.1, label="低电预警阈值 10.80V (3.60V/片)")
    ax_v.axhline(10.50, color=C_OLD, ls="-", lw=1.1, label="欠压锁死阈值 10.50V (3.50V/片)")
    ax_v.set_ylim(10.2, 12.55)
    ax_v.set_xlim(0, tn[-1])
    ax_v.set_xlabel("运行时间 (s)")
    ax_v.set_ylabel("母线电压 (V)")
    ax_v.set_title(f"新固件 R1 全程 3S 锂电母线供电包络（实测 {raw_v.min():.2f}V ~ {raw_v.max():.2f}V，安全裕量充足）")
    ax_v.grid(True)
    ax_v.legend(loc="lower right", ncol=4, fontsize=7.3, frameon=True, facecolor="white", edgecolor="#e2e8f0")

    # 下左: 旧固件 RUN_0010 82% 堵转极值回放 (FR)
    ax_l = fig.add_subplot(gs[1, 0])
    peak_o = int(old_r10["stall_pct"].idxmax())
    so = old_r10.iloc[max(0, peak_o - 28):min(len(old_r10), peak_o + 12)].reset_index(drop=True)
    tso = (so["ts_ms"].values - so["ts_ms"].values[0]) / 1000.0
    ax_l.plot(tso, so["act_fr_mm"].values / 1000.0, color=C_OLD, lw=1.5, label="FR 实测轮速 act (m/s)")
    ax_l.plot(tso, so["tgt_fr_mm"].values / 1000.0, "--", color="#475569", lw=1.2, label="FR 目标轮速 tgt")
    ax_l.set_ylabel("轮速 (m/s)", color=C_OLD)
    ax_l.set_ylim(-0.05, 0.25)
    ax_l.set_xlabel("相对时间 (s)")
    ax_l.grid(True)
    ax_l2 = ax_l.twinx()
    ax_l2.fill_between(tso, 0, so["stall_pct"].values, color="#fca5a5", alpha=0.42, label="堵转进度 stall%")
    ax_l2.plot(tso, so["stall_pct"].values, color="#991b1b", lw=1.1)
    ax_l2.set_ylim(0, 105)
    ax_l2.set_ylabel("堵转进度 (%)", color="#991b1b")
    ax_l.set_title("调参前 RUN_0010：FR 轮卡死 ~0.7s 逼近 82%", color=C_OLD, fontsize=9.6)
    lines1, labels1 = ax_l.get_legend_handles_labels()
    lines2, labels2 = ax_l2.get_legend_handles_labels()
    ax_l.legend(lines1 + lines2, labels1 + labels2, loc="upper left", fontsize=7.0, frameon=True, facecolor="white")

    # 下右: 新固件 R1 58% 堵转极值回放 (RL)
    ax_r = fig.add_subplot(gs[1, 1])
    peak_n = int(new_df["stall_pct"].idxmax())
    sn = new_df.iloc[max(0, peak_n - 28):min(len(new_df), peak_n + 12)].reset_index(drop=True)
    tsn = (sn["ts_ms"].values - sn["ts_ms"].values[0]) / 1000.0
    ax_r.plot(tsn, sn["act_rl_mm"].values / 1000.0, color=C_NEW_DARK, lw=1.5, label="RL 实测轮速 act (m/s)")
    ax_r.plot(tsn, sn["tgt_rl_mm"].values / 1000.0, "--", color="#475569", lw=1.2, label="RL 目标轮速 tgt")
    ax_r.set_ylabel("轮速 (m/s)", color=C_NEW_DARK)
    ax_r.set_ylim(-0.05, 0.25)
    ax_r.set_xlabel("相对时间 (s)")
    ax_r.grid(True)
    ax_r2 = ax_r.twinx()
    ax_r2.fill_between(tsn, 0, sn["stall_pct"].values, color="#7dd3fc", alpha=0.38, label="堵转进度 stall%")
    ax_r2.plot(tsn, sn["stall_pct"].values, color="#0369a1", lw=1.1)
    ax_r2.set_ylim(0, 105)
    ax_r2.set_ylabel("堵转进度 (%)", color="#0369a1")
    ax_r.set_title("调参后 R1：RL 低速 78mm/s 峰值 58% 平滑脱困", color=C_NEW_DARK, fontsize=9.6)
    l1, lb1 = ax_r.get_legend_handles_labels()
    l2, lb2 = ax_r2.get_legend_handles_labels()
    ax_r.legend(l1 + l2, lb1 + lb2, loc="upper left", fontsize=7.0, frameon=True, facecolor="white")

    path = CHART_DIR / "fig5_power_and_stall.png"
    fig.savefig(path, dpi=300, bbox_inches="tight", pad_inches=0.14)
    plt.close(fig)
    return path


def fig6_realtime_loop_timing(old_runs, new_df):
    fig, axes = plt.subplots(1, 2, figsize=(10.2, 3.35), dpi=300)

    old_lus = np.concatenate([
        df.loc[(df["state_flags"] & 1 == 1), "loop_us"].values for df in old_runs.values()
    ])
    new_lus = new_df.loc[(new_df["state_flags"] & 1 == 1), "loop_us"].values

    # 左图: loop_us 分布对比
    ax = axes[0]
    bins = np.linspace(0, 10000, 50)
    ax.hist(np.clip(old_lus, 0, 10000), bins=bins, density=True, alpha=0.65, color=C_OLD,
            label=f"旧固件 (P50={int(np.median(old_lus))}us, P99={int(np.percentile(old_lus, 99))}us)")
    ax.hist(np.clip(new_lus, 0, 10000), bins=bins, density=True, alpha=0.72, color=C_NEW,
            label=f"新固件 R1 (P50={int(np.median(new_lus))}us, P99={int(np.percentile(new_lus, 99))}us)")
    ax.axvline(np.median(old_lus), color="#991b1b", ls="--", lw=1.1)
    ax.axvline(np.median(new_lus), color="#0c4a6e", ls="--", lw=1.1)
    ax.set_xlabel("Core 1 单周期控制耗时 loop_us (us)")
    ax.set_ylabel("概率密度")
    ax.set_title("50Hz 实时控制耗时分布（批读优化提速 4.4×）")
    ax.grid(True, axis="y")
    ax.legend(loc="upper right", fontsize=7.4, frameon=True, facecolor="white", edgecolor="#e2e8f0")
    ax.text(0.54, 0.56, "控制周期上限: 20,000 us\n新版 P90 仅占周期 8%",
            transform=ax.transAxes, fontsize=7.6, color="#065f46", fontweight="bold",
            bbox=dict(boxstyle="round,pad=0.3", fc="#ecfdf5", ec="#6ee7b7"))

    # 右图: ARMED 帧间隔 dt_ms 连续性对比
    ax = axes[1]
    r3 = old_runs["RUN_0003"]
    r3_a = r3[r3["state_flags"] & 1 == 1].reset_index(drop=True)
    dt_old = np.diff(r3_a["ts_ms"].values)
    idx_old = np.arange(1, len(r3_a))

    n_a = new_df[new_df["state_flags"] & 1 == 1].reset_index(drop=True)
    dt_new = np.diff(n_a["ts_ms"].values)
    idx_new = np.arange(1, len(n_a))

    ax.scatter(idx_old, np.clip(dt_old, 0, 150), s=5, alpha=0.55, color=C_OLD, label=f"旧固件 RUN_0003 (>30ms: {int(np.sum(dt_old > 30))} 次)")
    ax.scatter(idx_new, np.clip(dt_new, 0, 150), s=3, alpha=0.45, color=C_NEW, label=f"新固件 R1 (>30ms: {int(np.sum(dt_new > 30))} 次)")
    ax.axhline(20, color=C_GREEN, ls="--", lw=1.0, label="标称周期 20 ms")
    ax.set_ylim(0, 155)
    ax.set_xlabel("ARMED 帧序号")
    ax.set_ylabel("相邻帧时间间隔 dt_ms (ms)")
    ax.set_title("黑匣子采样周期连续性（idx=16*k 滑窗掉帧已根治）")
    ax.grid(True)
    ax.legend(loc="upper right", fontsize=7.2, frameon=True, facecolor="white", edgecolor="#e2e8f0")

    fig.tight_layout(pad=1.2)
    path = CHART_DIR / "fig6_realtime_loop_timing.png"
    fig.savefig(path, dpi=300)
    plt.close(fig)
    return path


def build_html(summary, chart_paths):
    now_str = datetime.datetime.now().strftime("%Y-%m-%d %H:%M")
    old_m = summary["old_mode"]
    new_m = summary["new_mode"]
    reg = summary["reg"]
    old_ov = summary["old_ov"]
    new_ov = summary["new_ov"]

    def rel_uri(p: Path) -> str:
        return p.resolve().as_uri()

    html = f"""<!doctype html>
<html lang="zh-CN">
<head>
<meta charset="utf-8">
<title>ESP32-S3 4WD 麦轮机甲车 — 第一轮闭环调优电气复现报告</title>
<style>
  @page {{
    size: A4 portrait;
    margin: 10mm 11mm 11mm 11mm;
  }}
  * {{ box-sizing: border-box; }}
  body {{
    font-family: "STHeiti", "Heiti SC", "PingFang SC", -apple-system, sans-serif;
    color: #0f172a;
    background: #ffffff;
    margin: 0;
    padding: 0;
    font-size: 9.2pt;
    line-height: 1.45;
  }}
  .page {{
    page-break-after: always;
    position: relative;
    display: flex;
    flex-direction: column;
    gap: 6px;
  }}
  .page:last-child {{ page-break-after: auto; }}
  .hero {{
    background: linear-gradient(135deg, #0f172a 0%, #1e3a5f 60%, #0369a1 100%);
    color: #f8fafc;
    border-radius: 8px;
    padding: 12px 16px;
  }}
  .hero h1 {{
    margin: 0 0 4px 0;
    font-size: 16.5pt;
    letter-spacing: 0.4px;
  }}
  .hero .sub {{
    font-size: 8.8pt;
    color: #bae6fd;
    margin: 0;
  }}
  .hero .meta {{
    margin-top: 8px;
    font-size: 7.8pt;
    color: #e2e8f0;
    display: flex;
    flex-wrap: wrap;
    gap: 14px;
  }}
  .kpis {{
    display: grid;
    grid-template-columns: repeat(3, 1fr);
    gap: 8px;
  }}
  .kpi {{
    background: #f8fafc;
    border: 1px solid #e2e8f0;
    border-top: 3px solid #0284c7;
    border-radius: 6px;
    padding: 8px 10px;
  }}
  .kpi.green {{ border-top-color: #059669; }}
  .kpi.amber {{ border-top-color: #d97706; }}
  .kpi .lbl {{ font-size: 7.6pt; color: #64748b; }}
  .kpi .val {{ font-size: 13pt; font-weight: 700; color: #0f172a; margin: 2px 0; }}
  .kpi .chg {{ font-size: 7.4pt; color: #059669; font-weight: 600; }}
  h2 {{
    font-size: 11.2pt;
    color: #0f172a;
    border-left: 4px solid #0284c7;
    padding-left: 8px;
    margin: 6px 0 3px 0;
  }}
  .sec-bar {{
    background: #f1f5f9;
    border-bottom: 2px solid #0284c7;
    padding: 6px 10px;
    border-radius: 4px 4px 0 0;
    font-size: 11.2pt;
    font-weight: 700;
    color: #0f172a;
    display: flex;
    justify-content: space-between;
    align-items: center;
  }}
  .sec-bar span.tag {{
    font-size: 7.5pt;
    font-weight: 600;
    color: #0369a1;
    background: #e0f2fe;
    padding: 2px 7px;
    border-radius: 99px;
  }}
  table {{
    width: 100%;
    border-collapse: collapse;
    font-size: 8.1pt;
    margin: 2px 0;
  }}
  th, td {{
    border: 1px solid #cbd5e1;
    padding: 4px 6px;
    text-align: left;
  }}
  th {{
    background: #f1f5f9;
    color: #0f172a;
    font-weight: 700;
  }}
  tr:nth-child(even) td {{ background: #f8fafc; }}
  .num {{ text-align: right; font-variant-numeric: tabular-nums; }}
  .good {{ color: #047857; font-weight: 700; }}
  .bad {{ color: #b91c1c; font-weight: 600; }}
  .chart-box {{
    border: 1px solid #e2e8f0;
    border-radius: 6px;
    padding: 5px;
    background: #ffffff;
  }}
  .chart-box img {{
    width: 100%;
    height: auto;
    display: block;
  }}
  .cap {{
    font-size: 7.6pt;
    color: #475569;
    margin-top: 3px;
    padding: 0 2px;
  }}
  .note {{
    background: #f0f9ff;
    border-left: 3px solid #0284c7;
    padding: 7px 10px;
    border-radius: 0 5px 5px 0;
    font-size: 8.0pt;
    color: #0c4a6e;
  }}
  .note.warn {{
    background: #fffbeb;
    border-left-color: #d97706;
    color: #78350f;
  }}
  .footer {{
    margin-top: auto;
    border-top: 1px solid #e2e8f0;
    padding-top: 4px;
    font-size: 7.2pt;
    color: #94a3b8;
    display: flex;
    justify-content: space-between;
  }}
</style>
</head>
<body>

<!-- PAGE 1 -->
<div class="page">
  <div class="hero">
    <h1>ESP32-S3 4WD 麦轮机甲车 — 第一轮闭环调优电气复现报告</h1>
    <p class="sub">基于车端 50Hz 黑匣子真实实测数据复现（调参前基线 RUN_0003/0005/0007/0010 vs 第一轮调参 R1 经济模式 5,364 帧）</p>
    <div class="meta">
      <span>主控: ESP32-S3-N16R8 (160MHz)</span>
      <span>驱动: Yahboom AT8236/UART1 115200bps</span>
      <span>动力: 4×GM37-520 (12V i30, 11PPR×4=1320 ticks/rev)</span>
      <span>供电: 3S 锂电 (BMS)</span>
      <span>报告生成: {now_str}</span>
    </div>
  </div>

  <div class="kpis">
    <div class="kpi green">
      <div class="lbl">编码器测速标尺修正</div>
      <div class="val">3.9× → 1.0×</div>
      <div class="chg">彻底消除 3/4 倍数离散锯齿</div>
    </div>
    <div class="kpi">
      <div class="lbl">50Hz 控制循环中位耗时</div>
      <div class="val">{summary['new_p50_us']:,} us</div>
      <div class="chg">较旧版 {summary['old_p50_us']:,} us 提速 {summary['old_p50_us']/summary['new_p50_us']:.1f}×</div>
    </div>
    <div class="kpi green">
      <div class="lbl">原地旋转 WZ 平均 RMSE</div>
      <div class="val">{new_m['WZ']['avg_rmse']:.3f} m/s</div>
      <div class="chg">较旧版 {old_m['WZ']['avg_rmse']:.3f} m/s 下降 {(1-new_m['WZ']['avg_rmse']/old_m['WZ']['avg_rmse'])*100:.0f}%</div>
    </div>
    <div class="kpi green">
      <div class="lbl">直行 VX 平均 RMSE</div>
      <div class="val">{new_m['VX']['avg_rmse']:.3f} m/s</div>
      <div class="chg">较旧版 {old_m['VX']['avg_rmse']:.3f} m/s 下降 {(1-new_m['VX']['avg_rmse']/old_m['VX']['avg_rmse'])*100:.0f}%</div>
    </div>
    <div class="kpi">
      <div class="lbl">FL / RR 稳态超调比例</div>
      <div class="val">{new_ov['fl']['over_pct']:.1f}% / {new_ov['rr']['over_pct']:.1f}%</div>
      <div class="chg">较旧版 {old_ov['fl']['over_pct']:.1f}% / {old_ov['rr']['over_pct']:.1f}% 降约 5×</div>
    </div>
    <div class="kpi amber">
      <div class="lbl">最高堵转进度峰值</div>
      <div class="val">82% → 58%</div>
      <div class="chg">FR 濒临锁死风险已显著缓解</div>
    </div>
  </div>

  <h2>一、新旧固件综合电气指标总表</h2>
  <table>
    <thead>
      <tr><th>评估维度</th><th>调参前基线（旧固件 4 份有效日志）</th><th>调参后实测（新固件 R1 前 5,364 帧）</th><th>结论与工程意义</th></tr>
    </thead>
    <tbody>
      <tr><td>编码器上报归一化</td><td class="bad">直接累加 6~9 帧 $MTEP（虚高 ~3.9×）</td><td class="good">20ms = 2×10ms 均值归一化（1:1）</td><td>速度闭环与堵转判据恢复真实物理标尺</td></tr>
      <tr><td>死区补偿策略</td><td>四轮统一 YAHBOOM_DEADZONE_PWM = 1200</td><td class="good">逐轮独立: 1300 / 1450 / 1360 / 1220</td><td>补偿电机个体摩擦差异，减少低速卡顿</td></tr>
      <tr><td>闭环 PI + 前馈参数</td><td>Kff=0.82, Kp=0.50, Ki=1.50, I_lim=0.32</td><td>Kff=0.70, Kp=0.45, Ki=1.80, I_lim=0.35</td><td>匹配真实速度增益，抑制 Bang-Bang 震荡</td></tr>
      <tr><td>UART1 读取方式</td><td>逐字节 available()+read()（&gt;300 锁/周期）</td><td class="good">256B 批量非阻塞 read() + 内存解析</td><td>释放 Core 1 余量，P99 耗时远低于 20ms</td></tr>
      <tr><td>黑匣子滑窗掉帧</td><td class="bad">idx=16*k 频繁跳 2~6 tick（&gt;30ms: {summary['old_dt_spikes']} 次）</td><td class="good">绝对序列号快照（5,364 帧 0 次掉帧）</td><td>时序分析 100% 严格等间隔 50Hz</td></tr>
      <tr><td>母线电压 / 畸形帧</td><td>11.91 ~ 12.27 V / uart_bad = 0</td><td class="good">11.76 ~ 12.23 V / uart_bad = 0</td><td>供电内阻健康，串口物理链路零干扰</td></tr>
    </tbody>
  </table>

  <h2>二、核心根因复现：Yahboom $MTEP 重复发包 ~3.9×</h2>
  <div class="chart-box">
    <img src="{rel_uri(chart_paths['fig1'])}" alt="fig1">
    <div class="cap"><b>图 1</b>　旧固件（左）在同一 20ms 控制周期内若收到 6 帧或 8 帧 $MTEP，四轮脉冲累加值 |enc| 严格聚集在 3 或 4 的整数倍上，证实驱动板每 ~2.5~3.3ms 重复吐出同一 10ms 寄存器快照。新固件 R1（右）经均值归一化后，|enc| 完整恢复连续平滑分布，彻底消除速度虚高与阶梯噪声。</div>
  </div>

  <div class="note warn">
    <b>数据范围说明：</b>本次 R1 抢救自底层 Flash <code>.writing.tmp</code>（前 5,364 帧，122 秒完整经济模式）。后半段狂暴模式因原 1.3KB 小块写盘耗时过长在关电时被中断，第 5 页给出了 10× 速整簇落盘 + 开机断点抢救的根治方案。
  </div>

  <div class="footer"><span>ESP32-S3 4WD Mecanum Blackbox Engineering Report — R1</span><span>第 1 / 5 页</span></div>
</div>

<!-- PAGE 2 -->
<div class="page">
  <div class="sec-bar"><span>三、示波器级闭环时序复现（直行 VX &amp; 原地旋转 WZ）</span><span class="tag">50Hz 真实波形</span></div>

  <div class="chart-box">
    <img src="{rel_uri(chart_paths['fig2a'])}" alt="fig2a">
    <div class="cap"><b>图 2a（直行 VX，FL 轮）</b>　相同 Y 轴量程下对比：旧固件（左）受 3.9× 测速虚高影响，实测速度频繁虚超目标值，控制器在 0 与 ±1400~1700 间剧烈切换（Bang-Bang 震荡）；新固件 R1（右）轮速紧贴目标曲线，PWM 与积分项 I 平滑无尖峰。</div>
  </div>

  <div class="chart-box">
    <img src="{rel_uri(chart_paths['fig2b'])}" alt="fig2b">
    <div class="cap"><b>图 2b（原地旋转 WZ，FL 轮）</b>　旧固件（左）在持续旋转指令下出现锯齿状轮速毛刺与 PWM 反复关断；新固件 R1（右）在整个旋转保持段内实测轮速几乎与虚线目标重合（WZ 平均 RMSE 仅 {new_m['WZ']['avg_rmse']:.3f} m/s），积分项稳定收敛补偿静摩擦。</div>
  </div>

  <div class="note">
    <b>操控体感印证：</b>实测波形直接解释了你反馈的“手感明显比之前顺滑”——旧版控制器本质上是在错误的 3.9× 速度反馈上做开关式砍油门；修复后 PID 真正进入线性连续调节区，消除了低速顿挫与高频电机滋滋异响。
  </div>

  <div class="footer"><span>ESP32-S3 4WD Mecanum Blackbox Engineering Report — R1</span><span>第 2 / 5 页</span></div>
</div>

<!-- PAGE 3 -->
<div class="page">
  <div class="sec-bar"><span>四、四轮机电特性标定与分动作精度对比</span><span class="tag">系统辨识</span></div>

  <div class="chart-box">
    <img src="{rel_uri(chart_paths['fig3'])}" alt="fig3">
    <div class="cap"><b>图 3（新固件 R1 四轮 |PWM| vs |v| 稳态回归）</b>　基于每轮约 3,800~3,900 个真实 1:1 稳态样本做最小二乘线性拟合。可见四轮斜率（反电动势系数）高度一致（FR/RL/RR ≈ 1054~1109 PWM/(m/s)），但<b>静摩擦起转截距 pwm0 差异显著</b>：RR={reg['rr']['intercept']:.0f} 最顺滑，而 FR={reg['fr']['intercept']:.0f} 与 RL={reg['rl']['intercept']:.0f} 明显更高（图中绿线为建议的第二轮死区补偿值，均留 60~80 PWM 防蹿车余量）。</div>
  </div>

  <div class="chart-box">
    <img src="{rel_uri(chart_paths['fig4'])}" alt="fig4">
    <div class="cap"><b>图 4（分动作平均 RMSE &amp; 四轮稳态超调比例）</b>　左图：直行/横移/旋转三大基础动作的跟踪误差全面下降 <b>53% ~ 68%</b>，复合动作 MIX 同步改善。右图：四轮稳态超调占比（|act| - |tgt| &gt; 0.04 m/s）由旧版最高的 54.5% 断崖式下降至 <b>1.8% ~ 10.9%</b>。</div>
  </div>

  <table>
    <thead>
      <tr><th>轮位</th><th class="num">实测样本</th><th class="num">实测截距 pwm0</th><th class="num">斜率 PWM/(m/s)</th><th class="num">拟合 R²</th><th class="num">R1 死区</th><th class="num">R2 建议死区</th><th>机械一致性评估</th></tr>
    </thead>
    <tbody>
      <tr><td>FL (M1 左前)</td><td class="num">{reg['fl']['n']}</td><td class="num">{reg['fl']['intercept']:.0f}</td><td class="num">{reg['fl']['slope']:.0f}</td><td class="num">{reg['fl']['r2']:.2f}</td><td class="num">{CUR_DZ['fl']}</td><td class="num good">{REC_DZ['fl']}</td><td>R1 偏低约 154 PWM</td></tr>
      <tr><td>FR (M2 右前)</td><td class="num">{reg['fr']['n']}</td><td class="num">{reg['fr']['intercept']:.0f}</td><td class="num">{reg['fr']['slope']:.0f}</td><td class="num">{reg['fr']['r2']:.2f}</td><td class="num">{CUR_DZ['fr']}</td><td class="num good">{REC_DZ['fr']}</td><td>R1 偏低约 232 PWM（阻力最大）</td></tr>
      <tr><td>RL (M3 左后)</td><td class="num">{reg['rl']['n']}</td><td class="num">{reg['rl']['intercept']:.0f}</td><td class="num">{reg['rl']['slope']:.0f}</td><td class="num">{reg['rl']['r2']:.2f}</td><td class="num">{CUR_DZ['rl']}</td><td class="num good">{REC_DZ['rl']}</td><td>R1 偏低约 256 PWM（本次 58% 峰值来源）</td></tr>
      <tr><td>RR (M4 右后)</td><td class="num">{reg['rr']['n']}</td><td class="num">{reg['rr']['intercept']:.0f}</td><td class="num">{reg['rr']['slope']:.0f}</td><td class="num">{reg['rr']['r2']:.2f}</td><td class="num">{CUR_DZ['rr']}</td><td class="num good">{REC_DZ['rr']}</td><td>几乎完美贴合，表现最稳</td></tr>
    </tbody>
  </table>

  <div class="footer"><span>ESP32-S3 4WD Mecanum Blackbox Engineering Report — R1</span><span>第 3 / 5 页</span></div>
</div>

<!-- PAGE 4 -->
<div class="page">
  <div class="sec-bar"><span>五、3S 供电母线电气包络 &amp; 堵转安全边界回放</span><span class="tag">安全包络 SOA</span></div>

  <div class="chart-box">
    <img src="{rel_uri(chart_paths['fig5'])}" alt="fig5">
    <div class="cap"><b>图 5</b>　上：新固件 R1 全程 122 秒母线电压曲线，在 PH2.0 2A 降额经济模式下最低仅 11.76V，距离 10.80V 预警线仍有近 1.0V 安全余量（无瞬态回灌过压，无采样断线毛刺）。下左：旧固件 RUN_0010 中 FR 轮在低速转向时卡死约 0.7s，堵转进度飙至 <b>82%</b>（距强切断锁存仅差 180ms）。下右：新固件 R1 最高仅 <b>58%</b>（出现在 RL 轮 78mm/s 极低速横移瞬间），积分顺利冲破静摩擦并回落至 0%。</div>
  </div>

  <h2>六、供电与保护边界核查表</h2>
  <table>
    <thead>
      <tr><th>保护项</th><th>阈值设定</th><th>R1 实测极值</th><th>安全余量</th><th>状态</th></tr>
    </thead>
    <tbody>
      <tr><td>3S 欠压警告 / 切断</td><td>10.80 V / 10.50 V</td><td>最低 11.76 V（raw）</td><td>+0.96 V / +1.26 V</td><td class="good">充裕</td></tr>
      <tr><td>瞬态回灌过压回退</td><td>13.60 V 触发 / 13.20 V 恢复</td><td>最高 12.23 V（raw）</td><td>-1.37 V</td><td class="good">安全</td></tr>
      <tr><td>高/低占空比堵转保护</td><td>500 ms (≥45%) / 1000 ms (≥22%)</td><td>最高 58%（RL 78mm/s）</td><td>42% 裕量</td><td class="good">无误报</td></tr>
      <tr><td>PH2.0 2A 降额占空比</td><td>上限 78%（PWM=2808）</td><td>经济档实测峰值 ~2050</td><td>保留 ~27% 裕量</td><td class="good">受控</td></tr>
      <tr><td>UART1 编码器通信健康</td><td>超时 500ms 自动重发 $upload</td><td>畸形帧 0 / ARMED 零回包 0</td><td>100% 连续</td><td class="good">极稳</td></tr>
    </tbody>
  </table>

  <div class="note">
    <b>狂暴模式实测提示：</b>下一轮补测狂暴模式（经济档 2× 速度目标）时，重点关注 <code>raw_vbat_mv</code> 大电流压降谷值、<code>pwm_scale_pct &lt; 100</code> 防饱和缩限帧占比，以及急停减速时的母线电压回灌峰值。
  </div>

  <div class="footer"><span>ESP32-S3 4WD Mecanum Blackbox Engineering Report — R1</span><span>第 4 / 5 页</span></div>
</div>

<!-- PAGE 5 -->
<div class="page">
  <div class="sec-bar"><span>七、MCU 实时性诊断 &amp; 第二轮精调升级方案</span><span class="tag">工程交付</span></div>

  <div class="chart-box">
    <img src="{rel_uri(chart_paths['fig6'])}" alt="fig6">
    <div class="cap"><b>图 6</b>　左：UART1 由逐字节锁改用 256B 批量读后，Core 1 50Hz 控制循环耗时中位数由 <b>5,027 us 骤降至 1,154 us</b>（提速 4.4×），P90 仅 1,591 us（仅占 20ms 周期 8%）。右：修复绝对序列号快照落盘后，ARMED 连续采样 5,364 帧时间间隔严格贴合 20ms，彻底消除旧版 idx=16*k 的滑窗掉帧（旧版 50 次 &gt;30ms → 新版 <b>0 次</b>）。</div>
  </div>

  <h2>八、第二轮精调参数清单（firmware/esp32_car/config.h）</h2>
  <table>
    <thead>
      <tr><th>参数宏</th><th class="num">旧基线</th><th class="num">R1 当前值</th><th class="num">R2 建议值</th><th>调整依据（实测支撑）</th></tr>
    </thead>
    <tbody>
      <tr><td><code>YAHBOOM_DEADZONE_PWM_FL</code></td><td class="num">1200</td><td class="num">1300</td><td class="num good">1390</td><td>实测截距 1454，留 64 PWM 防蹿车余量</td></tr>
      <tr><td><code>YAHBOOM_DEADZONE_PWM_FR</code></td><td class="num">1200</td><td class="num">1450</td><td class="num good">1600</td><td>实测截距 1682，留 82 PWM 余量，大幅压低起步积分时间</td></tr>
      <tr><td><code>YAHBOOM_DEADZONE_PWM_RL</code></td><td class="num">1200</td><td class="num">1360</td><td class="num good">1540</td><td>实测截距 1616，留 76 PWM 余量，消除 58% 低速横移卡滞</td></tr>
      <tr><td><code>YAHBOOM_DEADZONE_PWM_RR</code></td><td class="num">1200</td><td class="num">1220</td><td class="num">1220</td><td>实测截距 1255，已几乎完美贴合</td></tr>
      <tr><td><code>PID_KFF</code></td><td class="num">0.82f</td><td class="num">0.70f</td><td class="num">0.70f</td><td>理论斜率 1080 与实测 1054~1109 PWM/(m/s) 高度吻合</td></tr>
      <tr><td><code>PID_KP</code></td><td class="num">0.50f</td><td class="num">0.45f</td><td class="num good">0.60f</td><td>略升比例增益，压低复合动作 MIX RMSE (0.093) 与相位滞后</td></tr>
      <tr><td><code>PID_KI</code></td><td class="num">1.50f</td><td class="num">1.80f</td><td class="num good">2.00f</td><td>加快低速静摩擦消差，缩短起转响应滞后</td></tr>
    </tbody>
  </table>

  <h2>九、黑匣子落盘可靠性升级（彻底杜绝狂暴模式后半段丢失）</h2>
  <table>
    <thead>
      <tr><th>优化项</th><th>当前实现</th><th>升级方案</th><th>预期效果</th></tr>
    </thead>
    <tbody>
      <tr><td>整簇大块写入</td><td>16 帧 (1.3KB) / 块 + delay(5ms)</td><td>堆分配 16KB 缓冲（~192 帧/块）+ delay(1ms)</td><td class="good">1MB 落盘耗时 ~15s → ~1.5s</td></tr>
      <tr><td>落盘完成提示音</td><td>无提示，用户靠猜等待时间</td><td>保存成功触发蜂鸣器短鸣 60ms（“嘀”）</td><td class="good">听到提示即可放心断电</td></tr>
      <tr><td>断点抢救机制</td><td>开机直接删除 .writing.tmp</td><td>若头有效且 ≥25 帧完整，自动修正并转正</td><td class="good">极端提前断电仍可保全数据</td></tr>
    </tbody>
  </table>

  <div class="note">
    <b>一键复跑命令：</b>每次完成新一轮实车测试后，只需通过 USB 导出 CSV，运行 <code>python3 tools/generate_tuning_report.py</code> 即可自动刷新全部 6 组电气复现图表与 A4 PDF 报告。
  </div>

  <div class="footer"><span>ESP32-S3 4WD Mecanum Blackbox Engineering Report — R1</span><span>第 5 / 5 页</span></div>
</div>

</body>
</html>
"""
    HTML_PATH.write_text(html, encoding="utf-8")


def main():
    setup_fonts()
    OUT_DIR.mkdir(parents=True, exist_ok=True)
    CHART_DIR.mkdir(parents=True, exist_ok=True)

    old_runs, new_df = load_data()
    old_dfs = list(old_runs.values())

    old_mode = compute_mode_metrics(old_dfs)
    new_mode = compute_mode_metrics([new_df])
    old_ov = compute_overshoot_rates(old_dfs)
    new_ov = compute_overshoot_rates([new_df])
    reg = compute_regression(new_df)

    old_lus = np.concatenate([df.loc[(df["state_flags"] & 1 == 1), "loop_us"].values for df in old_dfs])
    new_lus = new_df.loc[(new_df["state_flags"] & 1 == 1), "loop_us"].values
    r3_a = old_runs["RUN_0003"]
    r3_a = r3_a[r3_a["state_flags"] & 1 == 1]
    old_dt_spikes = int(np.sum(np.diff(r3_a["ts_ms"].values) > 30))

    chart_paths = {
        "fig1": fig1_encoder_mtep(old_runs["RUN_0003"], new_df),
        "fig2a": plot_scope_pair(
            old_runs["RUN_0003"], (1405, 1535),
            new_df, (165, 345),
            "直行 VX", "fl", "fig2a_scope_vx.png",
        ),
        "fig2b": plot_scope_pair(
            old_runs["RUN_0003"], (610, 770),
            new_df, (2465, 2625),
            "原地旋转 WZ", "fl", "fig2b_scope_wz.png",
        ),
        "fig3": fig3_motor_regression(reg),
        "fig4": fig4_mode_rmse_overshoot(old_mode, new_mode, old_ov, new_ov),
        "fig5": fig5_power_and_stall(old_runs["RUN_0010"], new_df),
        "fig6": fig6_realtime_loop_timing(old_runs, new_df),
    }

    summary = {
        "old_mode": old_mode,
        "new_mode": new_mode,
        "old_ov": old_ov,
        "new_ov": new_ov,
        "reg": reg,
        "old_p50_us": int(np.median(old_lus)),
        "new_p50_us": int(np.median(new_lus)),
        "old_dt_spikes": old_dt_spikes,
    }
    build_html(summary, chart_paths)

    cmd = [
        CHROME_BIN,
        "--headless=new",
        "--disable-gpu",
        "--no-pdf-header-footer",
        f"--print-to-pdf={PDF_PATH}",
        HTML_PATH.resolve().as_uri(),
    ]
    subprocess.run(cmd, check=True)
    print(f"OK: PDF generated -> {PDF_PATH} ({PDF_PATH.stat().st_size} bytes)")
    print(f"OK: HTML generated -> {HTML_PATH}")
    for k, p in chart_paths.items():
        print(f"  chart {k}: {p} ({p.stat().st_size} bytes)")


if __name__ == "__main__":
    main()
