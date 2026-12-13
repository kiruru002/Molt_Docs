"""Parse the UE probe records and validate every measurement."""
import argparse
import csv
import re
from pathlib import Path
from statistics import median

CASES = {"BenchCall": (100000, 1, 12942320),
         "BenchMath": (2000, 512, 65699240),
         "BenchRead": (2000, 128, 31740008)}
FIELDS = "mode run case round calls work checksum ns_per_call".split()
PATTERN = re.compile(r"PROBE row (\w+) (\d+) (\d+) (\d+) (\d+) ([0-9.]+)")

def collect(folder, mode, run):
    suffix = f"-{run}-{mode}.log"
    log = (folder / ("Speed" + suffix)).read_text(encoding="utf-8-sig", errors="replace")
    if log.count("PROBE finished 1") != 1 or any(s in log for s in
            (": Error:", "Fatal error", "Ensure condition failed", "PROBE mismatch")):
        raise ValueError("Failed run " + suffix)
    if mode == "release" and "loading the release wasm" not in log:
        raise ValueError("Release wasm not selected")
    if mode == "dev" and "no release wasm" not in log:
        raise ValueError("Expected the development wasm")
    for case, rnd, calls, work, checksum, ns in PATTERN.findall(log):
        yield (mode, run, case, int(rnd), int(calls), int(work), int(checksum), ns)

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("csv", type=Path)
    ap.add_argument("--logs", type=Path, help="Create CSV from the project's Saved/Logs directory")
    ap.add_argument("--extra", nargs=2, metavar=("LABEL", "LOG_DIR"))
    args = ap.parse_args()
    if args.logs:
        folders = {"dev": args.logs, "release": args.logs}
        if args.extra:
            folders[args.extra[0]] = Path(args.extra[1])
        rows = [row for mode, folder in folders.items() for run in (1, 2, 3)
                for row in collect(folder, mode, run)]
    else:
        with args.csv.open(encoding="utf-8-sig", newline="") as f:
            rows = [(r["mode"], int(r["run"]), r["case"], int(r["round"]),
                     int(r["calls"]), int(r["work"]), int(r["checksum"]), r["ns_per_call"])
                    for r in csv.DictReader(f)]
    data = {}
    for mode, run, case, rnd, calls, work, checksum, ns in rows:
        key = (mode, run, case, rnd)
        if key in data or CASES[case] != (calls, work, checksum) or not 0 < float(ns) < 1e12:
            raise ValueError(key)
        data[key] = float(ns)
    modes = list(dict.fromkeys(row[0] for row in rows))
    if not {"dev", "release"}.issubset(modes) or len(data) != len(modes) * 135:
        raise ValueError("Expected 135 rows per configuration")
    print("mode case run1 run2 run3 median minBatch maxBatch (ns/call)")
    for mode in modes:
        for case in CASES:
            groups = [[data[mode, run, case, rnd] for rnd in range(15)] for run in (1, 2, 3)]
            med = list(map(median, groups))
            print(mode, case, *med, median(med), min(map(min, groups)), max(map(max, groups)))
    if args.logs:
        with args.csv.open("w", encoding="utf-8", newline="") as f:
            writer = csv.writer(f)
            writer.writerow(FIELDS)
            writer.writerows(rows)

if __name__ == "__main__":
    main()

