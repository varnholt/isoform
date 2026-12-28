import unittest

from itch_notes import find_section, parse_groups, render

CHANGELOG = """# Changelog

## 1.1.0

### Features

- A new `twist` modifier. It turns a shape
  around its axis.

### Build

- CI runs faster.

## 1.0.0 - 2026-12-01

### Fixes

- Older entry.
"""


class ItchNotesTests(unittest.TestCase):
    def test_section_becomes_short_bullets_without_build_entries(self):
        groups = parse_groups(find_section(CHANGELOG, "v1.1.0"))
        self.assertEqual(render("1.1.0", groups),
                         "<h3>New in 1.1.0</h3>\n"
                         "<p><strong>Features</strong></p>\n"
                         "<ul>\n<li>A new <code>twist</code> modifier.</li>\n</ul>")

    def test_dated_heading_and_unknown_version(self):
        self.assertIn("- Older entry.", find_section(CHANGELOG, "1.0.0"))
        self.assertIsNone(find_section(CHANGELOG, "1.0"))


if __name__ == "__main__":
    unittest.main()
