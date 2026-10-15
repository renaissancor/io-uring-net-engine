"""Check 6: retired terms, read from doc/10 § 3a's "older names, retired"
column, must not appear in living docs (doc/10 itself excluded). A line that
says the name is retired/former/older is a historical mention and passes."""
import re

from links import ALLOW_TERM
from mdlib import ROOT, lines, living, rel, text

DOC10 = ROOT / "server-uring/doc/10-realtime-server-architecture.md"
HISTORICAL = re.compile(r"retired|former|older name|renamed|previously|was called|used to be", re.I)


def retired_terms():
    t, terms, col, inside = text(DOC10), [], None, False
    for line in t.split("\n"):
        if re.match(r"^#{2,4}\s+3a\b", line):
            inside = True
            continue
        if inside and re.match(r"^#{2,4}\s", line):
            break
        if inside and line.startswith("|"):
            cells = [c.strip() for c in line.strip().strip("|").split("|")]
            if col is None:
                col = next((i for i, c in enumerate(cells) if "retired" in c.lower()), None)
                continue
            if col < len(cells) and not set(cells[col]) <= set("-: "):
                for name in cells[col].split(","):
                    name = name.strip()
                    qual = re.findall(r"\(([^)]*)\)", name)
                    base = re.sub(r"\s*\([^)]*\)", "", name).strip()
                    # context-qualified names ("channel (as a room)") cannot be matched mechanically
                    if not base or base == "—" or '"' in base or " as " in f" {base} " or any(q.startswith("as ") for q in qual):
                        continue
                    terms.append(base)
    return terms


def check_terms(files, out):
    terms = retired_terms()
    if not terms:
        out.append(("terms", rel(DOC10), 0, "could not read the § 3a retired-names column"))
        return
    pat = re.compile(r"(?<![\w-])(" + "|".join(re.escape(t) for t in terms) + r")(?![\w-])")
    for p in files:
        r = rel(p)
        # the journal lists dated notes by their own titles, which use the old names
        if not living(r) or p == DOC10 or r == "design-notes/README.md":
            continue
        for ln, line in lines(text(p)):
            if HISTORICAL.search(line):
                continue
            for m in pat.finditer(line):
                if any(w == m.group(1) and re.search(rx, line) for w, rx in ALLOW_TERM):
                    continue
                out.append(("terms", r, ln, f"retired term '{m.group(1)}' (doc/10 § 3a)"))
