"""Markdown parsing shared by the doc checks. Stdlib only."""
import bisect
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SKIP = {".git", ".omc", "node_modules", "build", ".idea", "prefix"}
FROZEN = re.compile(r"^(design-notes/20\d\d-|design-notes/game-server/|design-notes/unbuilt-specs-2026-05/|result-notes/20\d\d-)")
FENCE = re.compile(r"^\s*(```|~~~)")
HEADING = re.compile(r"^(#{1,6})\s+(.*?)\s*#*\s*$")
SECNUM = re.compile(r"^(?:§\s*)?(?:Part\s+)?(\d+(?:\.\d+)*[a-z]?)\b")
LINK = re.compile(r"!?\[((?:[^\[\]]|\[[^\]]*\])*)\]\(\s*<?([^)\s>]*)>?(?:\s+\"[^\"]*\")?\s*\)")


def rel(p) -> str:
    return Path(p).resolve().relative_to(ROOT).as_posix()


def living(r: str) -> bool:
    return not FROZEN.match(r)


def repo_files():
    out = []
    for p in ROOT.rglob("*"):
        parts = p.relative_to(ROOT).parts
        if p.is_file() and not any(x in SKIP for x in parts):
            out.append(p)
    return sorted(out)


def md_files():
    return [p for p in repo_files() if p.suffix == ".md"]


_cache = {}


def text(p) -> str:
    p = Path(p)
    if p not in _cache:
        _cache[p] = p.read_text(errors="replace")
    return _cache[p]


def lines(t: str, fences=False):
    """(lineno, line) outside front matter, HTML comments and (unless fences) code fences."""
    rows = t.split("\n")
    start = 0
    if rows and rows[0] == "---":
        for i in range(1, len(rows)):
            if rows[i] == "---":
                start = i + 1
                break
    in_fence = in_comment = False
    for i in range(start, len(rows)):
        line = rows[i]
        if FENCE.match(line):
            in_fence = not in_fence
            if not fences:
                continue
        if in_fence and not fences:
            continue
        if in_comment:
            if "-->" not in line:
                continue
            in_comment, line = False, line.split("-->", 1)[1]
        if "<!--" in line and "-->" not in line.split("<!--", 1)[1]:
            in_comment, line = True, line.split("<!--", 1)[0]
        yield i + 1, line


def code_spans(line):
    return [(m.start(), m.end()) for m in re.finditer(r"`[^`]*`", line)]


def slug(h: str) -> str:
    s = re.sub(r"!?\[([^\]]*)\]\([^)]*\)", r"\1", h.strip()).replace("`", "")
    s = re.sub(r"<[^>]+>", "", s).lower()
    return re.sub(r"[^\w\- ]", "", s).replace(" ", "-")


def headings(t: str):
    return [(ln, m.group(2)) for ln, line in lines(t) if (m := HEADING.match(line))]


def anchors(t: str):
    seen, out = {}, set()
    for _, h in headings(t):
        b = slug(h)
        n = seen.get(b, 0)
        out.add(b if n == 0 else f"{b}-{n}")
        seen[b] = n + 1
    out.update(re.findall(r'<a\s+(?:name|id)="([^"]+)"', t))
    return out


def sections(t: str):
    """Section numbers from headings, bold pseudo-headings, and numbered list
    items inside a numbered section (§ 6.2 = item 2 of § 6)."""
    nums, cur = set(), None
    for _, line in lines(t):
        h = HEADING.match(line)
        if h:
            m = SECNUM.match(re.sub(r"^[*_`]+", "", h.group(2)))
            cur = m.group(1).rstrip(".") if m else None
            if cur:
                nums.add(cur)
            continue
        m = re.match(r"^\*\*(?:§\s*)?(?:Part\s+)?(\d+(?:\.\d+)*[a-z]?)[.:)\s]", line)
        if m:
            nums.add(m.group(1))
        m = re.match(r"^(\d+)\.\s+\S", line)
        if m and cur:
            nums.add(f"{cur}.{m.group(1)}")
    return nums


def labels(t: str):
    """Lower-cased headings and bold labels: what a named § may cite."""
    return [h.lower() for _, h in headings(t)] + [b.lower() for b in re.findall(r"\*\*([^*\n]+)\*\*", t)]


def sentences(t: str):
    """Yield (sentence, lineno_of(offset)). Paragraphs join across lines; a
    table row is its own paragraph; sentences split at . ! ? before a capital."""
    para, starts = [], []

    def flush():
        if not para:
            return
        s = " ".join(para)
        offs = list(starts)
        for m in _split(s):
            a, b = m
            yield s[a:b], (lambda o, a=a, offs=offs, sl=list(lnos): sl[bisect.bisect_right(offs, a + o) - 1])

    lnos = []
    for ln, line in lines(t):
        if not line.strip() or HEADING.match(line) or line.lstrip().startswith("|"):
            yield from flush()
            para, starts, lnos = [], [], []
            if line.lstrip().startswith("|"):
                yield line, (lambda o, ln=ln: ln)
            continue
        starts.append(sum(len(x) + 1 for x in para))
        lnos.append(ln)
        para.append(line)
    yield from flush()


def _split(s):
    a = 0
    for m in re.finditer(r"(?<=[.!?])\s+(?=[A-Z\[`*(\"])", s):
        yield a, m.start()
        a = m.end()
    yield a, len(s)
