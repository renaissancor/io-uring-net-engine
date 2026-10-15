"""Checks 1-3: markdown links + anchors, backticked repo paths, § citations."""
import fnmatch
import re
from pathlib import Path
from urllib.parse import unquote

from mdlib import (LINK, ROOT, anchors, code_spans, labels, lines, living, rel,
                   repo_files, sections, sentences, text)

ALL = repo_files()
NAMES = {}
for _p in ALL:
    NAMES.setdefault(_p.name, []).append(_p)
DIRNAMES = {d for p in ALL for d in p.relative_to(ROOT).parts[:-1]}
DATED = [p for p in ALL if re.match(r"(design|result)-notes/20\d\d-\d\d-\d\d-", rel(p)) and p.suffix == ".md"]
EXTS = (".md", ".h", ".cpp", ".py", ".yml", ".yaml", ".json", ".txt", ".sh", ".cmake", ".csv", ".toml")


def load_allowlist():
    """Untyped lines are path patterns; `cite <file> <text>` and
    `term <word> <regex>` lines are read by the citation and term checks."""
    f = Path(__file__).with_name("allowlist.txt")
    rows = [l.split(" #", 1)[0].strip() for l in f.read_text().splitlines()]
    rows = [r for r in rows if r and not r.startswith("#")]
    paths = [r for r in rows if not r.startswith(("cite ", "term "))]
    cites = [r.split(" ", 2)[1:] for r in rows if r.startswith("cite ")]
    terms = [r.split(" ", 2)[1:] for r in rows if r.startswith("term ")]
    return paths, cites, terms


ALLOW, ALLOW_CITE, ALLOW_TERM = load_allowlist()


def allowed(tok):
    t = re.sub(r"^(\.\./|\./)+", "", tok)
    for pat in ALLOW:
        if (pat.endswith("/") and (t.startswith(pat) or ("/" + pat) in "/" + t)) \
                or fnmatch.fnmatch(t, pat) or fnmatch.fnmatch(t.rsplit("/", 1)[-1], pat):
            return True
    return False


def resolve(src: Path, tok: str):
    """Resolve a bare path: file dir and ancestors, top-level dirs, the
    component's src/tests/doc, then by basename or path suffix anywhere."""
    bases, d = [], src.parent
    while ROOT in d.parents or d == ROOT:
        bases.append(d)
        if d == ROOT:
            break
        d = d.parent
    top = ROOT / rel(src).split("/")[0]
    bases += [c for c in ROOT.iterdir() if c.is_dir()] + [top / "src", top / "tests", top / "doc"]
    if "…" in tok:
        pre = tok.split("…")[0]
        for b in bases:
            if (b / pre).parent.is_dir() and list((b / pre).parent.glob((b / pre).name + "*")):
                return b / pre
        return None
    for b in bases:
        for c in (b / tok, b / (tok + ".h"), b / (tok + ".md")):
            if c.exists():
                return c
        if re.match(r"20\d\d-\d\d|\d\d$", Path(tok).name) and (b / tok).parent.is_dir():
            hits = sorted((b / tok).parent.glob(Path(tok).name + "*"))
            if hits:
                return hits[0]
    t = tok.rstrip("/")
    if "/" not in t:
        return (NAMES.get(t) or [None])[0]
    for p in ALL:
        r = rel(p)
        for cand in (t, t + ".h", t + ".md"):
            if r.endswith("/" + cand) or r == cand:
                return p
    if tok.endswith("/") and any(rel(p).startswith(t + "/") or ("/" + t + "/") in rel(p) for p in ALL):
        return ROOT
    return None


def check_links(files, out):
    for src in files:
        r = rel(src)
        for ln, line in lines(text(src)):
            spans = code_spans(line)
            for m in LINK.finditer(line):
                if any(a <= m.start() < b for a, b in spans):
                    continue
                tgt = m.group(2)
                if not tgt or re.match(r"^[a-z][a-z0-9+.-]*:", tgt, re.I):
                    continue
                path, _, frag = tgt.partition("#")
                dst = src if not path else (src.parent / unquote(path))
                if not dst.exists():
                    out.append(("links", r, ln, f"link target missing: {tgt}"))
                elif frag and dst.is_file() and dst.suffix == ".md" and unquote(frag).lower() not in anchors(text(dst)):
                    out.append(("links", r, ln, f"anchor missing: {tgt}"))


def check_paths(files, out):
    for src in files:
        r = rel(src)
        if not living(r):
            continue
        for ln, line in lines(text(src)):
            for m in re.finditer(r"`([^`\s]+)`", line):
                tok = m.group(1).rstrip(".,;:)\"'").lstrip("(\"'")
                if not re.fullmatch(r"[\w.\-/{}…]+", tok) or "://" in tok or tok.startswith(("/", "-")) or "..." in tok:
                    continue
                ext = tok.endswith(EXTS)
                if "/" not in tok and (not ext or tok.startswith(".")):
                    continue  # bare extensions such as `.cpp`
                if not ext and not tok.endswith("/") and tok.split("/")[0].lstrip(".") not in {x.lstrip(".") for x in DIRNAMES}:
                    continue  # u16/u32, recv/send: slash phrases, not paths
                if allowed(tok):
                    continue
                toks = [tok]
                hc = re.match(r"^(.*)\.h/\.?cpp$", tok)
                if hc:
                    toks = [hc.group(1) + ".h", hc.group(1) + ".cpp"]
                b = re.search(r"\{([^}]+)\}", tok)
                if b:
                    toks = [tok[:b.start()] + x + tok[b.end():] for x in b.group(1).split(",")]
                for t in toks:
                    if resolve(src, t) is None:
                        out.append(("paths", r, ln, f"path does not resolve: `{t}`"))


CITE = re.compile(r"§\s*(?:Part\s+)?(\d+(?:\.\d+)*[a-z]?)(?:\s*[–-]\s*(\d+(?:\.\d+)*[a-z]?))?"
                  r"|\bParts?\s+(\d+(?:\.\d+)*)(?:\s*(?:[–-]|and)\s*(\d+(?:\.\d+)*))?")
NAMED = re.compile(r'§\s*"([^"]+)"|§\s*([A-Z][A-Za-z0-9_-]+)\b')
REF = re.compile(r"\]\(([^)\s#]+\.md)(?:#[^)]*)?\)|`([\w./-]+\.md)`|(?<![\w/`])([\w-]+(?:/[\w.-]+)*\.md)\b"
                 r"|\b(doc/10)\b|\b(20\d\d-\d\d-\d\d)\b|\b(stage [ABC]|hypothesis)\b")
NICK = {"stage a": "-the-tick-budget-stage-a.md|-working-set-knob-", "stage b": "-stage-b-the-io-uring",
        "stage c": "-stage-c-tick-coalesced|-the-tick-budget-stage-c.md", "hypothesis": "-where-io-uring-becomes-meaningful"}


def targets(src, m):
    """-> (paths, ambiguous)"""
    if m.group(1):
        p = src.parent / unquote(m.group(1))
        return ([p] if p.exists() else []), False
    if m.group(2) or m.group(3):
        p = resolve(src, m.group(2) or m.group(3))
        return ([p] if p and p.is_file() else []), False
    if m.group(4):
        return [ROOT / "server-uring/doc/10-realtime-server-architecture.md"], False
    if m.group(6):
        return [p for p in DATED if re.search(NICK[m.group(6).lower()], p.name)], False
    c = [p for p in DATED if p.name.startswith(m.group(5))]
    return c, len(c) > 1


def norm(s):
    return re.sub(r"\s+", " ", s.replace("`", "")).strip().lower()


def check_citations(files, out):
    for src in files:
        r, live = rel(src), living(rel(src))
        for sent, line_of in sentences(text(src)):
            refs = list(REF.finditer(sent))
            for cm in list(CITE.finditer(sent)) + list(NAMED.finditer(sent)):
                named = cm.re is NAMED
                if named and cm.group(2) == "Part":
                    continue
                near = sorted(refs, key=lambda x: (x.start() > cm.start(), abs(cm.start() - x.start())))
                cands, amb, exact = [], set(), {src}
                for x in near:
                    ps, a = targets(src, x)
                    cands += ps
                    (amb if a else exact).update(ps)
                cands.append(src)
                if any(f == r and t in cm.group(0) for f, t in ALLOW_CITE):
                    continue
                keys = [norm(cm.group(1) or cm.group(2)).rstrip(". ")] if named else \
                    [n for n in cm.groups() if n]
                for k in keys:
                    hit = [p for p in cands if (any(k in norm(l) for l in labels(text(p))) if named else
                                                (k in sections(text(p)) or any(s.startswith(k + ".") for s in sections(text(p)))))]
                    where = line_of(cm.start())
                    if not hit:
                        why = "target not named in the same sentence" if not refs else \
                            "not in " + ", ".join(sorted({rel(p) for p in cands}))
                        out.append(("citations", r, where, f"{cm.group(0).strip()}: {why}"))
                    elif live and not any(p in exact for p in hit):
                        out.append(("citations", r, where, f"{cm.group(0).strip()}: target named only by an ambiguous date"))
