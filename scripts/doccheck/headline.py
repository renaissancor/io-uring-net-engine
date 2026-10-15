"""Check 5: headline-number registry (numbers.json), living docs only."""
import json
import re
from pathlib import Path

from mdlib import ROOT, lines, living, rel, text

REG = json.loads(Path(__file__).with_name("numbers.json").read_text())


def derive(value):
    if not value.startswith("derived:tests:"):
        return value
    comp = value.split(":")[-1]
    return str(sum(len(re.findall(r"^\s*TEST_CASE\(", p.read_text(), re.M))
                   for p in (ROOT / comp / "tests").rglob("*.cpp")))


def check_numbers(files, out):
    live = [p for p in files if living(rel(p))]
    for f in REG["facts"]:
        want = derive(f["value"])
        owner = ROOT / f["owner"]
        if not owner.exists():
            out.append(("numbers", "scripts/doccheck/numbers.json", 0, f"{f['key']}: owner {f['owner']} missing"))
        elif f.get("owner_regex"):
            m = re.search(f["owner_regex"], owner.read_text())
            if not m or m.group(1) != want:
                out.append(("numbers", f["owner"], 0, f"{f['key']}: owner no longer says {want} (registry stale)"))
        for p in live:
            for ln, line in lines(text(p), fences=True):
                if f.get("line_filter") and not re.search(f["line_filter"], line):
                    continue
                if f.get("line_exclude") and re.search(f["line_exclude"], line):
                    continue
                for m in re.finditer(f["regex"], line, re.I):
                    v = next(g for g in m.groups() if g)
                    if v != want:
                        out.append(("numbers", rel(p), ln, f"{f['key']}: quotes {v}, registry says {want} ({f['owner']})"))
    for b in REG["banned"]:
        for p in live:
            for ln, line in lines(text(p)):
                if line.lstrip().startswith("|") and re.search(b["regex"], line) and \
                        not (b.get("allow_if") and re.search(b["allow_if"], line)):
                    out.append(("numbers", rel(p), ln, f"banned in a living table: {b['key']}"))
