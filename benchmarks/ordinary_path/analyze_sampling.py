"""Symbolize the optional MinGW PC sampler; never treats it as a call tree."""

import csv
import re
import subprocess
import sys
from collections import Counter
from pathlib import Path


def symbolize(executable, samples, destination):
    with samples.open(encoding="utf-8-sig", newline="") as source:
        rows = list(csv.DictReader(source))
    image = subprocess.check_output(["objdump", "-p", str(executable)], text=True)
    base = int(re.search(r"ImageBase\s+([0-9a-fA-F]+)", image)[1], 16)
    counts = Counter(int(r["rva"], 16) + base for r in rows
                     if Path(r["module"]).name == executable.name)
    addresses = sorted(counts)
    output = subprocess.run(["addr2line", "-a", "-C", "-f", "-i", "-e", str(executable)],
                            input="\n".join(hex(a) for a in addresses) + "\n", text=True,
                            encoding="utf-8", capture_output=True, check=True).stdout
    blocks = re.split(r"(?m)^(0x[0-9a-fA-F]+)\s*\n", output)
    symbols = {}
    for i in range(1, len(blocks), 2):
        symbols[int(blocks[i], 16)] = blocks[i + 1].strip().splitlines()
    totals = Counter()
    locations = Counter()
    for address, count in counts.items():
        frames = symbols[address]
        joined = " ".join(frames)
        if "regex" in joined or "_Executor" in joined:
            category = "regex (including inlined regex containers)"
        elif "tts_front/core/utf8" in joined:
            category = "UTF-8"
        elif "tts_front/core/mapped" in joined:
            category = "mapping"
        elif "tts_front/core/tokenization" in joined:
            category = "tokenization"
        elif "std::" in joined:
            category = "other C++ library / inlined containers"
        else:
            category = "other application"
        totals[category] += count
        locations[(category, " | ".join(frames))] += count
    for row in rows:
        if Path(row["module"]).name != executable.name:
            totals["DLL: " + Path(row["module"]).name] += 1
    assert sum(totals.values()) == len(rows)
    destination.mkdir(parents=True, exist_ok=True)
    for filename, records, fields in (
            ("pc-categories.csv", [dict(category=k, samples=v, fraction=v / len(rows))
                                   for k, v in totals.most_common()],
             ["category", "samples", "fraction"]),
            ("pc-locations.csv", [dict(category=k[0], frames=k[1], samples=v)
                                  for k, v in locations.most_common()],
             ["category", "frames", "samples"])):
        with (destination / filename).open("w", encoding="utf-8", newline="") as out:
            writer = csv.DictWriter(out, fieldnames=fields)
            writer.writeheader()
            writer.writerows(records)
    print(len(rows), "sampled PCs:")
    for category, count in totals.most_common():
        print(f"{count:5} {count / len(rows):6.1%} {category}")


if __name__ == "__main__":
    symbolize(*(Path(arg) for arg in sys.argv[1:]))
