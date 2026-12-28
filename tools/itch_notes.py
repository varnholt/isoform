"""Print one CHANGELOG.md section as HTML for the itch.io page description.

The itch.io page keeps a "New in X.Y" section that butler does not update.
This script turns a changelog section into short bullets (the first sentence
of each entry) that can be pasted into the page's HTML editor. Build and
Documentation entries are left out unless --all is given.

    python tools/itch_notes.py 0.6.2
    python tools/itch_notes.py 0.6.2 --all --full
"""

import argparse
import html
import re
import sys
from pathlib import Path

CHANGELOG = Path(__file__).resolve().parent.parent / "CHANGELOG.md"
SKIPPED_GROUPS = {"build", "documentation"}
SENTENCE_END = re.compile(r"(?<=[.!?])\s+(?=[A-Z\"(`])")


def find_section(text, version):
    """Return the lines of the changelog section for version, or None."""
    version = version.lstrip("v")
    lines = text.splitlines()
    start = None
    for index, line in enumerate(lines):
        if not line.startswith("## "):
            continue
        if start is not None:
            return lines[start:index]
        if line[3:].split(" ")[0] == version:
            start = index + 1
    return lines[start:] if start is not None else None


def parse_groups(section):
    """Split a section into (group title, [entry text]) pairs."""
    groups = []
    for line in section:
        if line.startswith("### "):
            groups.append((line[4:].strip(), []))
        elif line.startswith("- "):
            if not groups:
                groups.append(("", []))
            groups[-1][1].append(line[2:].strip())
        elif line.startswith("  ") and groups and groups[-1][1]:
            groups[-1][1][-1] += " " + line.strip()
    return groups


def first_sentence(entry):
    return SENTENCE_END.split(entry, maxsplit=1)[0]


def to_html(entry):
    """Escape entry text and turn `code` spans into <code> tags."""
    parts = entry.split("`")
    out = []
    for index, part in enumerate(parts):
        escaped = html.escape(part, quote=False)
        out.append(f"<code>{escaped}</code>" if index % 2 else escaped)
    return "".join(out)


def render(version, groups, include_all=False, full=False):
    lines = [f"<h3>New in {html.escape(version.lstrip('v'))}</h3>"]
    for title, entries in groups:
        if not entries or (not include_all and title.lower() in SKIPPED_GROUPS):
            continue
        if title:
            lines.append(f"<p><strong>{html.escape(title)}</strong></p>")
        lines.append("<ul>")
        for entry in entries:
            text = entry if full else first_sentence(entry)
            lines.append(f"<li>{to_html(text)}</li>")
        lines.append("</ul>")
    return "\n".join(lines)


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("version", help="changelog version, for example 0.6.2")
    parser.add_argument("--all", action="store_true",
                        help="also include Build and Documentation entries")
    parser.add_argument("--full", action="store_true",
                        help="whole entries instead of their first sentence")
    parser.add_argument("--changelog", type=Path, default=CHANGELOG)
    args = parser.parse_args()

    section = find_section(args.changelog.read_text(encoding="utf-8"), args.version)
    if section is None:
        sys.exit(f"no section '## {args.version}' in {args.changelog}")
    print(render(args.version, parse_groups(section), args.all, args.full))


if __name__ == "__main__":
    main()
