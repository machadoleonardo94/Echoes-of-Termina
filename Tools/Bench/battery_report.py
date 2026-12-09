#!/usr/bin/env python3
"""
Battery / playtime report for a set of telemetry day files.

Why this does not just plot `HH:MM:SS`:

* The wall clock is only trustworthy after a run's first live NTP fix.  A cold
  boot restores the last persisted epoch, writes BOOT (and one early VOLT) with
  that stale clock, then jumps forward at TIME.
* Records are queued (8 deep in this run; 48 since 2026-12-02) and flushed in
  batches, and the flush is deferred while local audio or a lightshow holds the
  SD bus.  So file order is flush order, and a boot record can land *before*
  queued lines of the previous run.

Both are solved by rebuilding time from the monotonic `up=` counter:

    true_boot     = TIME.ts - TIME.up
    true_ts(line) = true_boot + line.up

Checked against the log: after the sync the residual `ts - (true_boot + up)` is
<= 6 s (integer-second truncation), so this is a reconstruction, not a fit.

    python Tools/Bench/battery_report.py 2026-12-01.txt 2026-12-02.txt \
        --png Firmware/echoes_of_termina/docs/diagrams/battery-24h.png
"""
from __future__ import annotations

import argparse
import datetime as dt
import re
from dataclasses import dataclass, field
from pathlib import Path

LINE_RE = re.compile(r"^(\d{2}:\d{2}:\d{2}),([A-Z_]+),(.*)$")
CUTOFF_MV = 3300
BLIND_MIN_S = 3600          # a gap longer than this inside a run is "not logged"


# --------------------------------------------------------------------------- #
# parsing
# --------------------------------------------------------------------------- #

@dataclass
class Ev:
    ts: dt.datetime          # wall clock as written
    t: dt.datetime           # reconstructed (true) time
    ev: str
    sub: str
    kv: dict
    up: int
    run: int = -1
    raw: str = ""

    def __getitem__(self, k):
        return self.kv.get(k)

    def i(self, k, default=None):
        v = self.kv.get(k)
        try:
            return int(v)
        except (TypeError, ValueError):
            return default


def parse_file(path: Path, day: dt.date) -> list[Ev]:
    out: list[Ev] = []
    for raw in path.read_text(encoding="utf-8").splitlines():
        raw = raw.strip()
        if not raw:
            continue
        m = LINE_RE.match(raw)
        if not m:
            print(f"  ! unparsed line in {path.name}: {raw[:70]}")
            continue
        hh, ev, rest = m.groups()
        kv, sub = {}, ""
        for part in rest.split(","):
            if "=" not in part:
                continue
            k, v = part.split("=", 1)
            if k == "ev":
                sub = v
            else:
                kv[k] = v
        h, mi, s = map(int, hh.split(":"))
        ts = dt.datetime.combine(day, dt.time(h, mi, s))
        out.append(Ev(ts=ts, t=ts, ev=ev, sub=sub, kv=kv,
                      up=int(kv.get("up", 0)), raw=raw))
    return out


# --------------------------------------------------------------------------- #
# runs + time reconstruction
# --------------------------------------------------------------------------- #

@dataclass
class Run:
    index: int
    lines: list[Ev] = field(default_factory=list)
    boot: Ev | None = None
    sync: Ev | None = None
    true_boot: dt.datetime | None = None
    timed: bool = False

    @property
    def build(self):
        return self.boot.i("build") if self.boot else None

    @property
    def reason(self):
        return self.boot["reason"] if self.boot else None

    @property
    def end(self):
        return self.true_boot + dt.timedelta(seconds=self.lines[-1].up)


def segment(rows: list[Ev]) -> list[Run]:
    runs: list[Run] = []
    cur: Run | None = None
    for r in rows:
        if cur is None or r.ev == "BOOT" or r.up < cur.lines[-1].up:
            cur = Run(index=len(runs))
            runs.append(cur)
        cur.lines.append(r)
        r.run = cur.index
        if r.ev == "BOOT" and cur.boot is None:
            cur.boot = r
        if r.ev == "TIME" and cur.sync is None and r.up <= 30:
            cur.sync = r
    for run in runs:
        if run.sync is not None:
            run.true_boot = run.sync.ts - dt.timedelta(seconds=run.sync.up)
            run.timed = True
        elif run.boot is not None:
            run.true_boot = run.boot.ts
        else:
            run.true_boot = run.lines[0].ts - dt.timedelta(seconds=run.lines[0].up)
        for e in run.lines:
            e.t = run.true_boot + dt.timedelta(seconds=e.up)
    return runs


# --------------------------------------------------------------------------- #
# intervals
# --------------------------------------------------------------------------- #

def merge(ivs):
    out = []
    for a, b in sorted(ivs):
        if b <= a:
            continue
        if out and a <= out[-1][1]:
            out[-1] = (out[-1][0], max(out[-1][1], b))
        else:
            out.append((a, b))
    return out


def subtract(base, holes):
    """base minus holes, both merged lists of (a, b)."""
    out = []
    for a, b in base:
        cur = a
        for h0, h1 in holes:
            if h1 <= cur or h0 >= b:
                continue
            if h0 > cur:
                out.append((cur, min(h0, b)))
            cur = max(cur, h1)
            if cur >= b:
                break
        if cur < b:
            out.append((cur, b))
    return out


def sleep_intervals(runs: list[Run]):
    """WAKE states how much sleep just ended, so it is the authoritative record."""
    ivs = []
    for run in runs:
        for e in run.lines:
            if e.ev == "WAKE":
                s = e.i("slept_s", 0)
                if s:
                    ivs.append((e.t - dt.timedelta(seconds=s), e.t))
    return merge(ivs)


def audio_sessions(runs: list[Run]):
    """start -> eof/stop/error, minus any paused stretch inside the session.

    `AUDIO ev=pause|resume` appear only from the 2026-12-02 firmware on; in older
    files the list is simply absent and `paused_s` stays 0.
    """
    out = []
    for run in runs:
        open_ = None
        paused_at = None
        for e in run.lines:
            if e.ev != "AUDIO":
                continue
            if e.sub == "start":
                if open_:
                    out.append({**open_, "end": None, "why": "replaced"})
                open_ = {"file": e["file"], "start": e.t, "run": run.index,
                         "paused_s": 0.0}
                paused_at = None
            elif e.sub == "pause":
                if open_ and paused_at is None:
                    paused_at = e.t
            elif e.sub == "resume":
                if open_ and paused_at is not None:
                    open_["paused_s"] += (e.t - paused_at).total_seconds()
                    paused_at = None
            elif e.sub in ("eof", "stop", "error"):
                if open_ is None:
                    continue
                if paused_at is not None:
                    open_["paused_s"] += (e.t - paused_at).total_seconds()
                    paused_at = None
                out.append({**open_, "end": e.t, "why": e.sub})
                open_ = None
        if open_:
            if paused_at is not None:
                open_["paused_s"] += (run.end - paused_at).total_seconds()
            out.append({**open_, "end": None, "why": "cut"})
    return out


def fmt_dur(sec: float) -> str:
    sec = int(round(sec))
    h, m, s = sec // 3600, (sec % 3600) // 60, sec % 60
    return f"{h}h{m:02d}m" if h else (f"{m}m{s:02d}s" if m else f"{s}s")


def short(path: str) -> str:
    p = path.replace(".mp3", "")
    return p if len(p) <= 34 else p[:31] + "..."


# --------------------------------------------------------------------------- #
# model
# --------------------------------------------------------------------------- #

def build(rows: list[Ev], runs: list[Run]):
    t0 = min(r.t for r in rows)
    t1 = max(r.t for r in rows)
    window = (t1 - t0).total_seconds()

    sleep = sleep_intervals(runs)
    sleep_s = sum((b - a).total_seconds() for a, b in sleep)

    on = merge([(run.true_boot, run.end) for run in runs])
    on_s = sum((b - a).total_seconds() for a, b in on)

    awake = subtract(on, sleep)
    awake_s = sum((b - a).total_seconds() for a, b in awake)

    # windows inside a run with no records at all: the queue dropped them
    blind = []
    for run in runs:
        pts = [run.true_boot] + sorted(e.t for e in run.lines) + [run.end]
        for a, b in zip(pts, pts[1:]):
            if (b - a).total_seconds() >= BLIND_MIN_S:
                blind.append((a, b))
    blind = merge(blind)
    blind_s = sum((b - a).total_seconds() for a, b in blind)

    drops = [(e.t, e.i("n", 0)) for e in rows if e.ev == "DROP"]

    audio = audio_sessions(runs)
    play = sum((s["end"] - s["start"]).total_seconds() - s["paused_s"]
               for s in audio if s["end"])
    cut = sum((runs[s["run"]].end - s["start"]).total_seconds() - s["paused_s"]
              for s in audio if not s["end"])

    volts = [(r.t, r.i("mv"), r.i("pct"), r.run) for r in rows
             if r.ev == "VOLT" and r.i("mv")]

    return dict(t0=t0, t1=t1, window=window, sleep=sleep, sleep_s=sleep_s,
                on=on, on_s=on_s, awake=awake, awake_s=awake_s,
                blind=blind, blind_s=blind_s, drops=drops,
                audio=audio, play=play, cut=cut, volts=volts)


# --------------------------------------------------------------------------- #
# chart
# --------------------------------------------------------------------------- #

def chart(rows, runs, m, png: Path, title: str):
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.dates as mdates
    from matplotlib.patches import Patch
    import matplotlib.pyplot as plt

    plt.rcParams.update({
        "font.family": "DejaVu Sans",
        "font.size": 8.6,
        "axes.edgecolor": "#9aa0a8",
        "axes.linewidth": 0.8,
        "axes.labelcolor": "#20242b",
        "text.color": "#20242b",
        "xtick.color": "#555b64",
        "ytick.color": "#555b64",
        "figure.facecolor": "white",
        "axes.facecolor": "white",
    })

    fig, (ax, ax2) = plt.subplots(
        2, 1, figsize=(13.6, 7.1), dpi=170, sharex=True,
        gridspec_kw={"height_ratios": [3.25, 1.0], "hspace": 0.06})

    t0, t1 = m["t0"], m["t1"]
    pad0 = t0 - dt.timedelta(minutes=30)
    pad1 = t1 + dt.timedelta(minutes=30)

    Y0, Y1 = -1.12, 0.98          # ribbon coordinates: state band / audio band
    STATE, AUDIO = -0.60, 0.40

    # ---- blind windows on the voltage panel -------------------------------
    for a, b in m["blind"]:
        ax.axvspan(a, b, color="#f8e9c4", alpha=0.75, lw=0, zorder=0)
        ax2.fill_betweenx([STATE - 0.34, STATE + 0.34], a, b, color="none",
                          edgecolor="#c79a3c", hatch="////", lw=0, zorder=5)
        ax2.annotate(f"no records * {fmt_dur((b - a).total_seconds())}",
                     xy=(a + (b - a) / 2, STATE), ha="center", va="center",
                     fontsize=7.2, color="#7a5310", zorder=6,
                     bbox=dict(boxstyle="round,pad=0.24", fc="#fffaf0",
                               ec="none", alpha=0.85))
        ax.annotate("153 records dropped\n(queue overflow during playback)",
                    xy=(a + (b - a) / 2, 4160), ha="center", va="center",
                    fontsize=7.4, color="#7a5310", zorder=6,
                    linespacing=1.3,
                    bbox=dict(boxstyle="round,pad=0.3", fc="#fffaf0",
                              ec="#d8b46a", lw=0.6, alpha=0.95))

    # ---- playback ---------------------------------------------------------
    for s in m["audio"]:
        end = s["end"] or runs[s["run"]].end
        ax2.fill_betweenx([AUDIO - 0.26, AUDIO + 0.26], s["start"], end,
                          color="#f0a03c", lw=0, zorder=4)
        if s["end"] is None:
            ax2.plot([end, end], [AUDIO - 0.30, AUDIO + 0.30],
                     color="#b26a00", lw=1.1, ls=":", zorder=5)

    # ---- state ribbon -----------------------------------------------------
    ax2.fill_betweenx([STATE - 0.34, STATE + 0.34], pad0, pad1,
                      color="#e6e7ea", lw=0, zorder=1)          # off
    for a, b in m["on"]:
        ax2.fill_betweenx([STATE - 0.34, STATE + 0.34], a, b,
                          color="#4f9d69", lw=0, zorder=2)      # awake
    for a, b in m["sleep"]:
        ax2.fill_betweenx([STATE - 0.34, STATE + 0.34], a, b,
                          color="#4a6fa5", lw=0, zorder=3)      # light sleep

    # ---- voltage ----------------------------------------------------------
    vt, vm = [], []
    for i, (t, mv, _pct, _run) in enumerate(m["volts"]):
        if i and (t - m["volts"][i - 1][0]).total_seconds() > 1800:
            vt.append(t)
            vm.append(float("nan"))
        vt.append(t)
        vm.append(mv)

    ax.plot(vt, vm, "-", lw=0.85, color="#2f6f9f", alpha=0.55, zorder=3)
    ax.scatter(vt, vm, s=12, color="#2f6f9f", edgecolor="white", lw=0.45,
               zorder=4, label="VOLT sample")

    # charge window (Dec 1, on USB: the STRESS runs say supply=usb)
    ax.axvspan(m["t0"], dt.datetime(2026, 12, 1, 20, 42),
               color="#dcebe0", alpha=0.55, lw=0, zorder=0)
    ax.annotate("USB / charging", xy=(dt.datetime(2026, 12, 1, 18, 55), 0.16),
                xycoords=("data", "axes fraction"), fontsize=7.4,
                color="#3d6b4b", ha="center", va="center", rotation=90)

    ax.axhline(CUTOFF_MV, color="#c0392b", lw=1.0, ls=(0, (4, 2)), zorder=2)
    ax.annotate(f"firmware cutoff {CUTOFF_MV} mV", xy=(pad0, CUTOFF_MV),
                xytext=(3, -3), textcoords="offset points", fontsize=7.4,
                color="#c0392b", va="top")

    # where the board resets as soon as audio plays (observed, not a spec)
    ax.axhspan(CUTOFF_MV, 3520, color="#c0392b", alpha=0.05, lw=0, zorder=0)
    ax.annotate("audio brownout zone",
                xy=(dt.datetime(2026, 12, 2, 10, 20), 3372), fontsize=7.2,
                color="#c0392b", ha="left", va="center", alpha=0.9)

    # standby is flat: say it on the plot, it is the reassuring half of the story
    ax.annotate("asleep: 3772 -> 3780 mV over 7h50m",
                xy=(dt.datetime(2026, 12, 2, 4, 10), 3848), fontsize=7.2,
                color="#3f6b8a", ha="left", va="bottom", alpha=0.95)

    # resets / brownouts
    low_brownouts = []
    for run in runs:
        if not run.boot or run.boot["reason"] != "BROWNOUT":
            continue
        mv = next((e.i("mv") for e in run.lines if e.ev == "VOLT"), None) or CUTOFF_MV
        ax.scatter([run.true_boot], [mv], marker="v", s=88,
                   color="#c0392b", edgecolor="white", lw=0.7, zorder=7)
        if mv < 3700:
            low_brownouts.append((run.true_boot, mv))
    # the three that matter are far apart; label them without collisions
    low_brownouts.sort()
    offsets = [(0, -19), (-9, 9), (9, -17)]
    for (t, mv), (dx, dy) in zip(low_brownouts, offsets):
        ax.annotate("brownout", xy=(t, mv), xytext=(dx, dy),
                    textcoords="offset points",
                    ha="left" if dx > 0 else ("right" if dx < 0 else "center"),
                    va="bottom", fontsize=7.2, color="#c0392b", zorder=8)
    if len(low_brownouts) < sum(1 for r in runs
                                if r.boot and r.boot["reason"] == "BROWNOUT"):
        ax.annotate("9 brownout boots, 17:28-18:45\n(on USB, not the cell)",
                    xy=(dt.datetime(2026, 12, 1, 17, 32), 3812),
                    fontsize=7.0, color="#c0392b", ha="left", va="top",
                    zorder=8, linespacing=1.3)

    # stress runs: only the battery one is interesting against the low cell
    for r in rows:
        if r.ev != "STRESS":
            continue
        bat = r["supply"] == "battery"
        ax.scatter([r.t], [r.i("v_off")], marker="*", s=200 if bat else 130,
                   color="#7b3fa0", edgecolor="white", lw=0.7, zorder=8,
                   alpha=1.0 if bat else 0.75)
        if bat:
            ax.annotate(f"stress, battery\n{r.i('v_off')} mV",
                        xy=(r.t, r.i("v_off")), xytext=(0, 13),
                        textcoords="offset points", ha="center", fontsize=7.0,
                        color="#5c2d78", zorder=8, linespacing=1.2)

    # boot ticks along the top
    trans = ax.get_xaxis_transform()
    for run in runs:
        if run.boot:
            ax.plot([run.true_boot, run.true_boot], [0.965, 1.0],
                    color="#8a8f98", lw=0.7, transform=trans, zorder=2,
                    clip_on=False)

    lo = min(CUTOFF_MV, min(v for v in vm if v == v)) - 55
    hi = max(max(v for v in vm if v == v), 4230) + 55
    ax.set_ylim(lo, hi)
    ax.set_ylabel("V_REG  (mV)", fontsize=9.5)
    ax.grid(True, axis="y", color="#e9ebee", lw=0.7, zorder=0)
    ax.grid(True, axis="x", color="#f2f3f5", lw=0.7, zorder=0)

    ax.set_title(title, loc="left", fontsize=12, fontweight="bold", pad=26,
                 color="#16181d")
    ax.annotate(
        f"awake {fmt_dur(m['awake_s'])} of {fmt_dur(m['window'])}"
        f"   |   light sleep {fmt_dur(m['sleep_s'])}"
        f"   |   playback {fmt_dur(m['play'])} logged",
        xy=(0, 1.012), xycoords="axes fraction", va="bottom", fontsize=8.0,
        color="#5b616b")
    ax.annotate("each tick = boot", xy=(1.0, 1.004), xycoords="axes fraction",
                ha="right", va="bottom", fontsize=7.0, color="#6b7280")

    # ---- bottom axis cosmetics -------------------------------------------
    ax2.set_ylim(Y0, Y1)
    ax2.set_yticks([STATE, AUDIO])
    ax2.set_yticklabels(["state", "audio"], fontsize=7.6)
    ax2.tick_params(axis="y", length=0)
    for s in ("top", "right"):
        ax2.spines[s].set_visible(False)
        ax.spines[s].set_visible(False)

    ax2.xaxis.set_major_locator(mdates.HourLocator(byhour=range(0, 24, 3)))
    ax2.xaxis.set_major_formatter(mdates.DateFormatter("%H:%M"))
    ax2.set_xlim(pad0, pad1)
    ax2.grid(True, axis="x", color="#f2f3f5", lw=0.7, zorder=0)
    ax2.set_xlabel("local time (America/Sao_Paulo)", fontsize=8.2)

    # day boundaries, so the axis never repeats the date on every tick
    for day in sorted({t0.date(), t1.date()}):
        mid = dt.datetime.combine(day, dt.time(0, 0))
        if pad0 < mid < pad1:
            for a in (ax, ax2):
                a.axvline(mid, color="#b9bec6", lw=0.9, zorder=1)
            ax2.annotate(day.strftime("%d %b"), xy=(mid, 1.0),
                         xytext=(4, -2), textcoords="offset points",
                         xycoords=("data", "axes fraction"), va="top",
                         fontsize=7.6, color="#4b5563", fontweight="bold")
    ax2.annotate(t0.strftime("%d %b"), xy=(pad0, 1.0), xytext=(2, -2),
                 textcoords="offset points",
                 xycoords=("data", "axes fraction"), va="top",
                 fontsize=7.6, color="#4b5563", fontweight="bold")

    legend = [
        plt.Line2D([], [], color="#2f6f9f", marker="o", ms=4, lw=1,
                   label="V_REG sample"),
        Patch(color="#4f9d69", label="awake"),
        Patch(color="#4a6fa5", label="light sleep"),
        Patch(color="#e6e7ea", label="powered off"),
        Patch(facecolor="none", edgecolor="#c79a3c", hatch="////",
              label="awake, records dropped"),
        Patch(color="#f0a03c", label="playback (logged)"),
        plt.Line2D([], [], ls=":", color="#b26a00", lw=1.2,
                   label="playback end lost"),
        plt.Line2D([], [], lw=0, marker="v", color="#c0392b", ms=6,
                   label="brownout boot"),
        plt.Line2D([], [], lw=0, marker="*", color="#7b3fa0", ms=11,
                   label="stress run"),
    ]
    fig.legend(handles=legend, loc="lower center", bbox_to_anchor=(0.5, -0.035),
               ncol=9, fontsize=7.4, frameon=False, handlelength=1.5,
               columnspacing=1.5, handletextpad=0.5)

    fig.savefig(png, bbox_inches="tight", facecolor="white", pad_inches=0.14)
    plt.close(fig)


# --------------------------------------------------------------------------- #
# report
# --------------------------------------------------------------------------- #

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("files", nargs="+")
    ap.add_argument("--png", type=Path)
    ap.add_argument("--title", default="Echoes V1 - V_REG and activity, 2026-12-01 -> 12-02")
    args = ap.parse_args()

    rows: list[Ev] = []
    for f in args.files:
        p = Path(f)
        rows += parse_file(p, dt.date.fromisoformat(p.stem))
    runs = segment(rows)
    m = build(rows, runs)

    print(f"lines={len(rows)}  runs={len(runs)}  "
          f"span={m['t0']:%Y-%m-%d %H:%M} -> {m['t1']:%Y-%m-%d %H:%M}  "
          f"({fmt_dur(m['window'])})")

    resid = [(e.ts - e.t).total_seconds() for run in runs if run.timed
             for e in run.lines if e.up > run.sync.up + 5]
    if resid:
        print(f"time reconstruction residual (post-sync): max {max(resid):.0f}s, "
              f"mean {sum(resid)/len(resid):.2f}s over {len(resid)} lines")

    print(f"\non {fmt_dur(m['on_s'])} | light sleep {fmt_dur(m['sleep_s'])} | "
          f"off {fmt_dur(m['window'] - m['on_s'])} | window {fmt_dur(m['window'])}")
    print(f"awake {fmt_dur(m['awake_s'])} "
          f"({100 * m['awake_s'] / m['window']:.1f}% of window) = "
          f"{fmt_dur(m['awake_s'] - m['blind_s'])} logged + "
          f"{fmt_dur(m['blind_s'])} not logged")
    print(f"playtime {fmt_dur(m['play'])} in {sum(1 for s in m['audio'] if s['end'])} "
          f"complete sessions | {fmt_dur(m['cut'])} in "
          f"{sum(1 for s in m['audio'] if not s['end'])} sessions whose end was lost")
    for s in m["audio"]:
        d = (s["end"] - s["start"]).total_seconds() if s["end"] else None
        print(f"   {s['start']:%d %H:%M:%S}  {(fmt_dur(d) if d else '   --  '):>7}  "
              f"{s['why']:<8} {short(s['file'])}")
    for t, n in m["drops"]:
        print(f"   DROP at {t:%d %H:%M:%S}: {n} records discarded")
    print()
    for b in m["blind"]:
        print(f"   no records {b[0]:%d %H:%M:%S} -> {b[1]:%d %H:%M:%S} "
              f"({fmt_dur((b[1]-b[0]).total_seconds())})")

    if args.png:
        chart(rows, runs, m, args.png, args.title)
        print(f"\nwrote {args.png}")


if __name__ == "__main__":
    main()
