"""Report-only checks: orphans (unreachable from README.md by links) and the
design-notes front matter beyond what check_status.py gates."""
import re
from collections import deque
from urllib.parse import unquote

from mdlib import LINK, ROOT, code_spans, lines, rel, text

SCHEMA = {"status", "superseded_by", "still_holds", "amended_by", "reconstructed", "note"}


def check_orphans(files, out):
    adj = {}
    for p in files:
        for _, line in lines(text(p)):
            spans = code_spans(line)
            for m in LINK.finditer(line):
                t = m.group(2).partition("#")[0]
                if not t or re.match(r"^[a-z][a-z0-9+.-]*:", t, re.I) or any(a <= m.start() < b for a, b in spans):
                    continue
                d = (p.parent / unquote(t)).resolve()
                if d.is_dir():
                    d = next((d / n for n in ("README.md", "INDEX.md") if (d / n).exists()), d)
                adj.setdefault(p.resolve(), set()).add(d)
    seen, q = {(ROOT / "README.md").resolve()}, deque([(ROOT / "README.md").resolve()])
    while q:
        for v in adj.get(q.popleft(), ()):
            if v not in seen:
                seen.add(v)
                q.append(v)
    for p in files:
        if p.resolve() not in seen:
            out.append(("orphans", rel(p), 0, "not reachable from README.md by markdown links"))


def check_frontmatter(out):
    dn = ROOT / "design-notes"
    readme = text(dn / "README.md")
    rows = re.findall(r"^\| \[`([\d-]+)`\]\(([^)]+)\) \|", readme, re.M)
    for i, (d, f) in enumerate(rows):
        if not (dn / f).exists():
            out.append(("frontmatter", "design-notes/README.md", 0, f"journal row -> {f} missing"))
        elif d != f[:10]:
            out.append(("frontmatter", "design-notes/README.md", 0, f"journal row date {d} != {f}"))
        if i and d < rows[i - 1][0]:
            out.append(("frontmatter", "design-notes/README.md", 0, f"journal out of date order at {f}"))
    for p in sorted(dn.glob("20*.md")):
        t = text(p)
        if not t.startswith("---\n"):
            continue
        fm = t[4:t.find("\n---\n", 4)]
        keys = {l.split(":", 1)[0].strip() for l in fm.splitlines() if ":" in l and not l.startswith(" ")}
        for k in sorted(keys - SCHEMA):
            out.append(("frontmatter", rel(p), 1, f"front-matter key `{k}` not in the documented schema"))
        for tgt in re.findall(r"^  - (\S+)", fm, re.M):
            m = re.match(r"(\d{4}-\d\d-\d\d)", tgt.rsplit("/", 1)[-1])
            if m and m.group(1) < p.name[:10]:
                out.append(("frontmatter", rel(p), 1, f"successor/amendment {tgt} is dated before the note"))
