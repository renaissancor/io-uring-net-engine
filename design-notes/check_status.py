#!/usr/bin/env python3
"""Lint the design-notes status front matter against the journal.

Every dated note (YYYY-MM-DD-*.md) must open with a front-matter block.
Checks, all reported together, exit 1 on any:

- only the documented keys appear (KEYS below);
- `status` is one of proposed | accepted | superseded;
- a superseded note names at least one existing `superseded_by` successor
  and says what `still_holds`;
- every `superseded_by` / `amended_by` target exists (block or [a, b] list);
- `reconstructed` is a YYYY-MM-DD date;
- the note has exactly one row in the README.md journal, the row's date
  cell equals the file name's date, and the row's summary starts with the
  status word in bold, e.g. **Superseded**.

    python3 design-notes/check_status.py
"""
import re
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
STATUSES = {"proposed", "accepted", "superseded"}
LIST_KEYS = {"superseded_by", "amended_by"}
KEYS = {"status", "still_holds", "reconstructed", "note"} | LIST_KEYS
DATE = re.compile(r"^\d{4}-\d{2}-\d{2}$")


def parse_list(val: str):
    """`[a, b]` or `a` -> ['a', 'b'] / ['a']; empty -> []."""
    val = val.strip()
    if val.startswith("[") and val.endswith("]"):
        val = val[1:-1]
    return [item.strip() for item in val.split(",") if item.strip()]


def front_matter(text: str):
    if not text.startswith("---\n"):
        return None
    end = text.find("\n---\n", 4)
    if end < 0:
        return None
    fm, key = {}, None
    for line in text[4:end].splitlines():
        if line.startswith("  - ") and key in LIST_KEYS:
            fm[key].append(line[4:].strip())
        elif ":" in line and not line.startswith(" "):
            key, _, val = line.partition(":")
            key, val = key.strip(), val.strip()
            fm[key] = parse_list(val) if key in LIST_KEYS else val
    return fm


def journal_rows(readme: str, name: str):
    return re.findall(rf"^\|[^|]*\]\({re.escape(name)}\)[^|]*\|(.*)$", readme, re.M), \
        re.findall(rf"^\|\s*\[`?([0-9-]+)`?\]\({re.escape(name)}\)", readme, re.M)


def check(path: Path, readme: str):
    errors = []
    fm = front_matter(path.read_text())
    if fm is None:
        return [f"{path.name}: no front matter"]
    for key in sorted(set(fm) - KEYS):
        errors.append(f"{path.name}: unknown key {key!r} (allowed: {sorted(KEYS)})")
    status = fm.get("status")
    if status not in STATUSES:
        errors.append(f"{path.name}: status {status!r} not in {sorted(STATUSES)}")
    if status == "superseded":
        if not fm.get("superseded_by"):
            errors.append(f"{path.name}: superseded without superseded_by")
        if not fm.get("still_holds"):
            errors.append(f"{path.name}: superseded without still_holds")
    for key in LIST_KEYS:
        for target in fm.get(key, []):
            if not (HERE / target).exists():
                errors.append(f"{path.name}: {key} -> {target} does not exist")
    rec = fm.get("reconstructed")
    if rec is not None and not DATE.match(rec):
        errors.append(f"{path.name}: reconstructed {rec!r} is not YYYY-MM-DD")

    summaries, dates = journal_rows(readme, path.name)
    if not summaries:
        return errors + [f"{path.name}: not in README.md journal"]
    if len(summaries) > 1:
        errors.append(f"{path.name}: {len(summaries)} journal rows, expected 1")
    file_date = path.name[:10]
    if not dates or dates[0] != file_date:
        errors.append(f"{path.name}: journal date {dates[:1]} != file date {file_date}")
    m = re.match(r"\s*\*\*(\w+)\*\*", summaries[0])
    word = m.group(1) if m else None
    if status and word != status.capitalize():
        errors.append(f"{path.name}: journal row starts with {word!r}, "
                      f"expected **{status.capitalize()}**")
    return errors


def main() -> int:
    readme = (HERE / "README.md").read_text()
    errors = []
    for path in sorted(HERE.glob("[0-9][0-9][0-9][0-9]-[0-9][0-9]-[0-9][0-9]-*.md")):
        errors += check(path, readme)
    for e in errors:
        print(e)
    print(f"{len(errors)} problem(s)" if errors else "ok")
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())
