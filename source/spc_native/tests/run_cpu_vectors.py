#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Usage: run_cpu_vectors.py <cpu_vectors binary> <SingleStepTests/spc700 v1 folder>"""
import json, pathlib, subprocess, sys

binary, folder = sys.argv[1], pathlib.Path(sys.argv[2])
proc = subprocess.Popen([binary], stdin=subprocess.PIPE, text=True)
for path in sorted(folder.glob("*.json")):
    op, out = int(path.stem, 16), []
    for t in json.loads(path.read_text()):
        row = [op]
        for state in (t["initial"], t["final"]):
            row += [state[k] for k in ("pc", "a", "x", "y", "sp", "psw")]
            row.append(len(state["ram"]))
            for addr, val in state["ram"]:
                row += [addr, val]
        row.append(len(t["cycles"]))
        for addr, val, kind in t["cycles"]:
            row += [{"read": "r", "write": "w"}.get(kind, "i"),
                    0 if addr is None else addr, -1 if val is None else val]
        out.append(" ".join(map(str, row)))
    proc.stdin.write("\n".join(out) + "\n")
proc.stdin.close()
sys.exit(proc.wait())
