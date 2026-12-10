"""Extract copper resistance of the Marajoara V3 power nets from the KiCad layout.

Reads Marajoara_V3.kicad_pcb, builds the copper graph of every net, and reports

  * total track length per layer / per width,
  * the shortest copper path between two pads of interest (the actual current
    path, which is what a lumped series resistor should represent),
  * R for 35 um (1 oz) copper at 20 C and at the temperature under test.

The point of the exercise: a lumped SPICE model of a power path that stops at the
component pins silently drops the PCB.  This script measures how large that
omission is, so the simulation can put the copper back where it belongs.

Usage:
    python Hardware/Simulation/tools/pcb_power_traces.py
    python Hardware/Simulation/tools/pcb_power_traces.py --json out.json
"""
from __future__ import annotations

import argparse
import heapq
import json
import math
import re
from collections import defaultdict
from pathlib import Path

PCB = (Path(__file__).resolve().parents[3]
       / "Hardware" / "PCBs" / "Marajoara_V3" / "Marajoara_V3.kicad_pcb")

RHO_CU_20C = 1.724e-8      # ohm.m, annealed copper at 20 C
ALPHA_CU = 0.00393         # 1/K
COPPER_T = 35e-6           # m, 1 oz (stackup says 0.035 mm)


# --------------------------------------------------------------------------- sexpr
_TOKEN = re.compile(r'\(|\)|"(?:[^"\\]|\\.)*"|[^\s()]+')


def tokenize(text: str):
    for m in _TOKEN.finditer(text):
        yield m.group(0)


def parse(text: str):
    """Minimal S-expression parser -> nested lists (strings unquoted)."""
    stack: list[list] = [[]]
    for tok in tokenize(text):
        if tok == "(":
            stack.append([])
        elif tok == ")":
            done = stack.pop()
            stack[-1].append(done)
        elif tok.startswith('"'):
            stack[-1].append(tok[1:-1].replace('\\"', '"').replace("\\\\", "\\"))
        else:
            stack[-1].append(tok)
    return stack[0][0]


def find_all(node, key: str):
    out = []
    for item in node:
        if isinstance(item, list) and item and item[0] == key:
            out.append(item)
    return out


def first(node, key: str, default=None):
    for item in node:
        if isinstance(item, list) and item and item[0] == key:
            return item
    return default


def fnum(x) -> float:
    return float(x)


# --------------------------------------------------------------------------- model
class Board:
    def __init__(self, path: Path):
        self.tree = parse(path.read_text(encoding="utf-8", errors="replace"))
        self.nets: dict[int, str] = {}
        for net in find_all(self.tree, "net"):
            if len(net) >= 3 and str(net[1]).isdigit():
                self.nets[int(net[1])] = net[2]
        self.segments = []      # (net, layer, x1, y1, x2, y2, width)
        self.arcs = []
        self.vias = []          # (net, x, y, drill)
        self.zones = defaultdict(list)   # net -> [(layer, area_mm2)]
        self.pads = defaultdict(list)    # net -> [(ref, pad, x, y)]
        self._parse_copper()
        self._parse_footprints()

    # -- copper -------------------------------------------------------------
    def _parse_copper(self):
        for seg in find_all(self.tree, "segment"):
            net = int(first(seg, "net")[1]) if first(seg, "net") else 0
            layer = first(seg, "layer")[1]
            width = fnum(first(seg, "width")[1])
            x1, y1 = map(fnum, first(seg, "start")[1:3])
            x2, y2 = map(fnum, first(seg, "end")[1:3])
            self.segments.append((net, layer, x1, y1, x2, y2, width))
        for arc in find_all(self.tree, "arc"):
            net = int(first(arc, "net")[1]) if first(arc, "net") else 0
            layer = first(arc, "layer")[1]
            width = fnum(first(arc, "width")[1])
            x1, y1 = map(fnum, first(arc, "start")[1:3])
            xm, ym = map(fnum, first(arc, "mid")[1:3])
            x2, y2 = map(fnum, first(arc, "end")[1:3])
            # length: chord plus 4/3 * sagitta bulge (approximation of a circular arc)
            chord = math.dist((x1, y1), (x2, y2))
            sag = abs((xm - x1) * (y2 - y1) - (ym - y1) * (x2 - x1)) / (chord or 1)
            length = chord * (1 + 8 / 3 * (sag / chord) ** 2) if chord else 0.0
            self.arcs.append((net, layer, x1, y1, x2, y2, width, length))
        for via in find_all(self.tree, "via"):
            net = int(first(via, "net")[1]) if first(via, "net") else 0
            x, y = map(fnum, first(via, "at")[1:3])
            drill = fnum(first(via, "drill")[1])
            self.vias.append((net, x, y, drill))
        for zone in find_all(self.tree, "zone"):
            net = int(first(zone, "net")[1]) if first(zone, "net") else 0
            for fp in find_all(zone, "filled_polygon"):
                layer = first(fp, "layer")[1]
                pts = [(fnum(p[1]), fnum(p[2])) for p in find_all(first(fp, "pts"), "xy")]
                area = 0.0
                for i in range(len(pts) - 1):
                    area += pts[i][0] * pts[i + 1][1] - pts[i + 1][0] * pts[i][1]
                self.zones[net].append((layer, abs(area) / 2))

    # -- footprints ---------------------------------------------------------
    def _parse_footprints(self):
        for fp in find_all(self.tree, "footprint"):
            at = first(fp, "at")
            ox, oy = fnum(at[1]), fnum(at[2])
            theta = math.radians(fnum(at[3])) if len(at) > 3 else 0.0
            c, s = math.cos(theta), math.sin(theta)
            ref = ""
            for prop in find_all(fp, "property"):
                if len(prop) > 2 and prop[1] == "Reference":
                    ref = prop[2]
            for pad in find_all(fp, "pad"):
                name = pad[1]
                net = first(pad, "net")
                if not net:
                    continue
                n = int(net[1])
                pat = first(pad, "at")
                lx, ly = fnum(pat[1]), fnum(pat[2])
                # KiCad stores Y down; the file's angle turns the footprint anticlockwise
                px = ox + lx * c + ly * s
                py = oy - lx * s + ly * c
                size = first(pad, "size")
                pw, ph = (fnum(size[1]), fnum(size[2])) if size else (0.0, 0.0)
                self.pads[n].append((ref, str(name), px, py, pw, ph))

    # -- analysis -----------------------------------------------------------
    def net_geometry(self, net: int):
        segs = [s for s in self.segments if s[0] == net]
        arcs = [a for a in self.arcs if a[0] == net]
        by_layer = defaultdict(float)
        by_width = defaultdict(float)
        for _, layer, x1, y1, x2, y2, w in segs:
            L = math.dist((x1, y1), (x2, y2))
            by_layer[layer] += L
            by_width[w] += L
        for _, layer, *_rest in arcs:
            L = _rest[-1]
            w = _rest[2]
            by_layer[layer] += L
            by_width[w] += L
        return segs, arcs, by_layer, by_width

    def shortest_path(self, net: int, pad_a: tuple[str, str], pad_b: tuple[str, str]):
        """Dijkstra over the copper graph of one net, in the two named pads' frame.

        Nodes are quantised to 1 um so wire endpoints that agree in KiCad agree here.
        Returns (length_mm, layers_used, n_nodes, path_pts).
        """
        def key(x, y):
            return (round(x * 1000), round(y * 1000))

        segs, arcs, _, _ = self.net_geometry(net)
        graph = defaultdict(list)
        coords = {}
        for _, layer, x1, y1, x2, y2, w in segs:
            a, b = key(x1, y1), key(x2, y2)
            coords[a] = (x1, y1)
            coords[b] = (x2, y2)
            L = math.dist((x1, y1), (x2, y2))
            graph[a].append((b, L, layer, w))
            graph[b].append((a, L, layer, w))
        for _, layer, x1, y1, x2, y2, w, L in arcs:
            a, b = key(x1, y1), key(x2, y2)
            coords[a] = (x1, y1)
            coords[b] = (x2, y2)
            graph[a].append((b, L, layer, w))
            graph[b].append((a, L, layer, w))
        # vias stitch layers: a via joins the layers at its own point
        via_pts = defaultdict(set)
        for n, x, y, _d in self.vias:
            if n == net:
                via_pts[key(x, y)].add("F.Cu")
                via_pts[key(x, y)].add("B.Cu")

        # Pads are copper too: every track endpoint that lands inside a pad is
        # shorted to that pad's node, so a net that is only joined through pad
        # copper still routes.  (KiCad regularly ends two tracks on one large pad
        # at different points, which leaves the track graph in two components.)
        def pad_node(p):
            return ("PAD", p[0], p[1], round(p[2], 2), round(p[3], 2))

        for p in self.pads[net]:
            ref, name, px, py, pw, ph = p
            node = pad_node(p)
            graph[node]  # touch
            coords[node] = (px, py)
            rx, ry = max(pw, 0.2) / 2 + 0.05, max(ph, 0.2) / 2 + 0.05
            for n, (nx, ny) in list(coords.items()):
                if isinstance(n, tuple) and len(n) == 2 and n[0] == "PAD":
                    continue
                if abs(nx - px) <= rx and abs(ny - py) <= ry:
                    graph[node].append((n, 0.0, "PAD", 0.0))
                    graph[n].append((node, 0.0, "PAD", 0.0))

        def resolve(pad):
            ref, name = pad
            return [p for p in self.pads[net] if p[0] == ref and p[1] == name]

        srcs = {pad_node(p) for p in resolve(pad_a)}
        dsts = {pad_node(p) for p in resolve(pad_b)}
        if not srcs or not dsts:
            return None

        dist = {s: 0.0 for s in srcs}
        prev = {}
        pq = [(0.0, s) for s in srcs]
        heapq.heapify(pq)
        hit = None
        while pq:
            d, u = heapq.heappop(pq)
            if u in dsts:
                hit = u
                break
            if d > dist.get(u, 1e9) + 1e-12:
                continue
            for v, L, layer, w in graph[u]:
                nd = d + L
                if nd < dist.get(v, 1e9) - 1e-12:
                    dist[v] = nd
                    prev[v] = (u, layer, w, L)
                    heapq.heappush(pq, (nd, v))
        if hit is None:
            return None
        path, cur = [], hit
        while cur in prev:
            u, layer, w, L = prev[cur]
            path.append((u, cur, layer, w, L))
            cur = u
        path.reverse()
        layers = sorted({p[2] for p in path if p[2]})
        return dist[hit], layers, len(path), path


def r_of(length_mm: float, width_mm: float, temp_c: float = 20.0) -> float:
    """Series resistance of a straight bar, ohm."""
    if width_mm <= 0:
        return 0.0
    rho = RHO_CU_20C * (1 + ALPHA_CU * (temp_c - 20.0))
    return rho * (length_mm * 1e-3) / (width_mm * 1e-3 * COPPER_T)


# The power path, in the order current flows.  Every hop is one lumped resistor.
HOPS = [
    # label, net, from pad, to pad
    ("BATT1 -> F1", 13, ("BATT1", "1"), ("F1", "2")),
    ("BATT2 -> F2", 14, ("BATT2", "1"), ("F2", "1")),
    ("+BATT (fuse) -> Q1.S", 3, ("F1", "1"), ("Q1", "2")),
    ("Q1.D -> Q3.D  (V_EN)", 55, ("Q1", "3"), ("Q3", "3")),
    ("Q3.S -> Q4.S  (MID)", 127, ("Q3", "2"), ("Q4", "2")),
    ("Q4.D -> C25 (+)  (VCC)", 50, ("Q4", "3"), ("C25", "1")),
    ("Q4.D -> J5 (strip VCC)", 50, ("Q4", "3"), ("J5", "1")),
    ("Q4.D -> U6.VIN", 50, ("Q4", "3"), ("U6", "7")),
    ("Q4.D -> U7.VIN", 50, ("Q4", "3"), ("U7", "7")),
    ("Q4.D -> U3.VIN (3V3 LDO)", 50, ("Q4", "3"), ("U3", "1")),
    ("VUSB: D1.A -> R39", 52, ("D1", "2"), ("R39", "2")),
    ("VUSB: J2.VBUS -> D1.A", 52, ("J2", "A9"), ("D1", "2")),
]
SPK_HOPS = [
    ("U6.OUT+ -> J3.1", 15, ("U6", "9"), ("J3", "1")),
    ("U6.OUT- -> J3.2", 16, ("U6", "10"), ("J3", "2")),
    ("U7.OUT+ -> J4.1", 17, ("U7", "9"), ("J4", "1")),
    ("U7.OUT- -> J4.2", 18, ("U7", "10"), ("J4", "2")),
]


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--json")
    ap.add_argument("--temp", type=float, default=20.0)
    ap.add_argument("--out", default=str(Path(__file__).resolve().parent
                                          / ".." / "marajoara_v3_power"))
    args = ap.parse_args()

    board = Board(PCB)
    rows = []
    print(f"board: {PCB.name}  nets: {len(board.nets)}  segments: {len(board.segments)}"
          f"  vias: {len(board.vias)}  footprints-pads: {sum(len(v) for v in board.pads.values())}")
    print()
    print(f"{'net':<34}{'len F.Cu':>10}{'len B.Cu':>10}{'width(s)':>18}{'R@20C':>9}{'R@85C':>8}")
    print("-" * 92)
    for net, name in sorted(board.nets.items(), key=lambda kv: kv[0]):
        segs, arcs, by_layer, by_width = board.net_geometry(net)
        if not segs and not arcs:
            continue
        lf, lb = by_layer.get("F.Cu", 0), by_layer.get("B.Cu", 0)
        widths = sorted(by_width)
        # resistance if the whole net were one series bar of its dominant width
        wdom = max(by_width, key=by_width.get) if by_width else 0
        r20 = r_of(lf + lb, wdom, 20)
        r85 = r_of(lf + lb, wdom, 85)
        print(f"{name[:33]:<34}{lf:>10.1f}{lb:>10.1f}"
              f"{','.join(f'{w:g}' for w in widths)[:18]:>18}{r20*1e3:>8.2f}m{r85*1e3:>7.2f}m")

    print()
    print("POWER PATH HOPS (shortest copper path between pads, R summed per segment)")
    print(f"{'hop':<40}{'len mm':>9}{'layers':>13}{'R@20C':>9}{'R@85C':>8}{'widths':>16}")
    print("-" * 96)
    for label, net, pa, pb in HOPS + SPK_HOPS:
        res = board.shortest_path(net, pa, pb)
        if res is None:
            print(f"{label:<40}{'-- no path --':>40}")
            continue
        length, layers, n, path = res
        r20 = sum(r_of(p[4], p[3], 20) for p in path)
        r85 = sum(r_of(p[4], p[3], 85) for p in path)
        widths = sorted({p[3] for p in path if p[3]})
        print(f"{label:<40}{length:>9.2f}{'/'.join(layers)[:12]:>13}"
              f"{r20*1e3:>8.2f}m{r85*1e3:>7.2f}m"
              f"{','.join(f'{w:g}' for w in widths)[:16]:>16}")
        rows.append(dict(label=label, net=board.nets[net], net_id=net,
                         length_mm=round(length, 3), layers=layers,
                         widths_mm=widths,
                         r20_mohm=round(r20 * 1e3, 3), r85_mohm=round(r85 * 1e3, 3)))

    if args.json:
        Path(args.json).write_text(json.dumps(rows, indent=2), encoding="utf-8")
        print(f"\nwrote {args.json}")


if __name__ == "__main__":
    main()
