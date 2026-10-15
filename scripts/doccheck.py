#!/usr/bin/env python3
"""Documentation consistency checks for this repository.

    python3 -I scripts/doccheck.py [--fail-only]

Living docs (root README/AGENTS/CLAUDE, component READMEs, component doc/**,
result-notes/README.md, design-notes/README.md) FAIL the run. Frozen material
(dated design-note bodies, design-notes/game-server/**,
design-notes/unbuilt-specs-2026-05/**, dated result notes) is REPORTED only:
those bodies are true as of their date and are never revised.

Checks: links (links + anchors), paths (backticked repo paths, living only,
allowlist in scripts/doccheck/allowlist.txt), citations (§ / Part numbered and
named, target named in the same sentence), units (one doc per source unit),
numbers (registry in scripts/doccheck/numbers.json, living only), terms
(doc/10 § 3a retired names, living only). Report-only always: orphans,
frontmatter. The design-notes status gate is design-notes/check_status.py.
"""
import sys
from collections import Counter
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent / "doccheck"))

from headline import check_numbers  # noqa: E402
from links import check_citations, check_links, check_paths  # noqa: E402
from mdlib import living, md_files  # noqa: E402
from report import check_frontmatter, check_orphans  # noqa: E402
from terms import check_terms  # noqa: E402
from units import check_units  # noqa: E402

REPORT_ONLY = {"orphans", "frontmatter"}


def main() -> int:
    files = md_files()
    found = []
    check_links(files, found)
    check_paths(files, found)
    check_citations(files, found)
    check_units(found)
    check_numbers(files, found)
    check_terms(files, found)
    check_orphans(files, found)
    check_frontmatter(found)
    fails = [f for f in found if f[0] not in REPORT_ONLY and living(f[1])]
    reports = [f for f in found if f not in fails]
    for tag, rows in (("FAIL", fails), ("REPORT", [] if "--fail-only" in sys.argv else reports)):
        for check, path, line, msg in sorted(rows, key=lambda f: (f[0], f[1], f[2])):
            print(f"{tag:6} {check:11} {path}:{line}: {msg}")
    by = Counter(f[0] for f in fails)
    rb = Counter(f[0] for f in reports)
    print(f"\n{len(files)} markdown files checked")
    for c in sorted(set(by) | set(rb)):
        print(f"  {c:11} fail {by[c]:4}   report-only {rb[c]:4}")
    print(f"doccheck: {len(fails)} failure(s) in living docs, {len(reports)} report-only finding(s)")
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
