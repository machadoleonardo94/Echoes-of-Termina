"""Minimal reader for LTspice .raw files (transient / DC sweep / operating point).

LTspice 26 writes the header as UTF-16LE and the payload as one float64 time
value followed by float32 values for every other variable.  Older LTspice
writes an ASCII header and all-float64 payload.  Both are handled here.
"""
import re
import numpy as np


def read_raw(path):
    with open(path, "rb") as f:
        blob = f.read()

    if blob[1:2] == b"\x00":  # UTF-16LE header (LTspice 26)
        marker = b"B\x00i\x00n\x00a\x00r\x00y\x00:\x00\n\x00"
        i = blob.find(marker)
        if i < 0:
            raise ValueError("no Binary marker")
        head = blob[: i + len(marker)].decode("utf-16-le", errors="replace")
        off = i + len(marker)
        utf16 = True
    else:
        i = blob.find(b"Binary:\n")
        head = blob[: i + 8].decode("latin-1", errors="replace")
        off = i + 8
        utf16 = False

    nvars = int(re.search(r"No\. Variables:\s*(\d+)", head).group(1))
    npoints = int(re.search(r"No\. Points:\s*(\d+)", head).group(1))
    plotname = re.search(r"Plotname:\s*(.+)", head).group(1).strip()
    flags = re.search(r"Flags:\s*(.+)", head).group(1)

    lines = head.splitlines()
    start = next(i for i, l in enumerate(lines) if l.startswith("Variables:"))
    names = []
    for l in lines[start + 1:]:
        parts = l.split("\t")
        if len(parts) >= 3:
            names.append(parts[2].strip())
        if len(names) == nvars:
            break

    payload = len(blob) - off
    if "real" in flags and payload == npoints * (8 + (nvars - 1) * 4):
        dt = np.dtype([("t", "<f8"), ("v", "<f4", nvars - 1)])
        a = np.frombuffer(blob, dtype=dt, count=npoints, offset=off)
        out = {"time": a["t"].astype(float)}
        for i, n in enumerate(names[1:]):
            out[n] = a["v"][:, i].astype(float)
    else:
        a = np.frombuffer(blob, dtype="<f8", count=nvars * npoints,
                          offset=off).reshape(npoints, nvars)
        out = {n: a[:, i] for i, n in enumerate(names)}
    return plotname, out


if __name__ == "__main__":
    import sys
    plot, d = read_raw(sys.argv[1])
    t = d["time"]
    print(plot, len(t), "points", t[0], "..", t[-1])
    for k in list(d)[:8]:
        print(f"{k:12s}", d[k][:3])
