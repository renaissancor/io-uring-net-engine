"""Check 4: one doc per source unit (engine-uring, server-uring); every unit in
client-bench's code map; INDEX rows == src units; Source: lines; count words."""
import re

from mdlib import ROOT, text

WORDS = {w: i for i, w in enumerate(
    "zero one two three four five six seven eight nine ten eleven twelve thirteen "
    "fourteen fifteen sixteen seventeen eighteen nineteen twenty".split())}


def stems(src):
    return {p.relative_to(src).with_suffix("").as_posix() for p in src.rglob("*")
            if p.suffix in (".h", ".cpp") and p.stem != "_placeholder"}


def expand(tok):
    m = re.search(r"\{([^}]+)\}", tok)
    return [tok[:m.start()] + a + tok[m.end():] for a in m.group(1).split(",")] if m else [tok]


def check_units(out):
    for comp in ("engine-uring", "server-uring"):
        src, doc = ROOT / comp / "src", ROOT / comp / "doc"
        idx_rel = f"{comp}/doc/INDEX.md"
        units = stems(src)
        docs = {p.relative_to(doc).with_suffix("").as_posix() for p in doc.rglob("*.md")
                if p.name not in ("INDEX.md", "README.md", "TEMPLATE.md") and not re.match(r"\d\d-", p.name)}
        for u in sorted(units - docs):
            out.append(("units", idx_rel, 0, f"src unit `{u}` has no doc/{u}.md"))
        for d in sorted(docs - units):
            out.append(("units", f"{comp}/doc/{d}.md", 0, f"doc has no src unit `{d}`"))
        idx = text(doc / "INDEX.md")
        rows = {}
        for ln, line in enumerate(idx.split("\n"), 1):
            m = re.match(r"^\| (?:[^`|]+\| )?`([^`]+)` \| `([^`]+)` \|.*\[[^\]]+\]\(([^)]+)\) \|\s*$", line)  # optional leading tier column
            if m:
                rows[m.group(1)] = ln
                for t in expand(m.group(2)):
                    if not (ROOT / comp / t).exists():
                        out.append(("units", idx_rel, ln, f"row `{m.group(1)}`: source {t} missing"))
                if not (doc / m.group(3)).exists():
                    out.append(("units", idx_rel, ln, f"row `{m.group(1)}`: doc {m.group(3)} missing"))
        for u in sorted(units - set(rows)):
            out.append(("units", idx_rel, 0, f"src unit `{u}` has no INDEX row"))
        for u in sorted(set(rows) - units):
            out.append(("units", idx_rel, rows[u], f"INDEX row `{u}` has no src unit"))
        for ln, line in enumerate(idx.split("\n"), 1):
            for m in re.finditer(r"\b(\w+) units, (\w+) docs", line):
                a, b = WORDS.get(m.group(1).lower()), WORDS.get(m.group(2).lower())
                if (a, b) != (len(units), len(docs)):
                    out.append(("units", idx_rel, ln, f"'{m.group(0)}' but {len(units)} units / {len(docs)} docs"))
        for d in sorted(docs):
            f = doc / f"{d}.md"
            m = re.search(r"\*\*Source:\*\*(.*)", text(f))
            if not m:
                out.append(("units", f"{comp}/doc/{d}.md", 0, "no **Source:** line"))
                continue
            ln = text(f)[:m.start()].count("\n") + 1
            for tok in re.findall(r"`([^`]+)`", m.group(1)):
                for x in expand(tok):
                    if not (ROOT / comp / (x if x.startswith("src/") else "src/" + x)).exists():
                        out.append(("units", f"{comp}/doc/{d}.md", ln, f"**Source:** `{x}` does not exist"))
    cb = ROOT / "client-bench"
    idx = text(cb / "doc/INDEX.md")
    for u in sorted(stems(cb / "src")):
        if f"src/{u}.h" not in idx and f"src/{u}.cpp" not in idx:
            out.append(("units", "client-bench/doc/INDEX.md", 0, f"src unit `src/{u}` not in the code map"))
    for p in sorted((cb / "tools").glob("*.py")) + sorted(cb.glob("*.py")):
        r = p.relative_to(cb).as_posix()
        if f"`{r}`" not in idx:
            out.append(("units", "client-bench/doc/INDEX.md", 0, f"`{r}` not in the code map"))
