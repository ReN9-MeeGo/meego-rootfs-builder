#!/usr/bin/env python3
"""theme-px-to-mm.py THEMES_DIR: give pixel sizes in Nokia's styles in mm.

10 px are 1 mm at the N9's 254 ppi, so nothing changes there, and on other
screens fonts, sizes and margins follow the ppi of the target like the rest of
the theme. Image borders stay in image pixels. Only the shared widgets and the
settings pages; apps have pixel layouts of their own.
"""
import pathlib
import re
import sys

DIRS = ("libmeegotouchviews", "libmeegotouchextensions", "duicontrolpanel",
        "libdatepicker2", "libtimepicker", "lib*applet", "lib*applet2",
        "libconn*", "libdisplaylanguage", "libregionformat")
COMMENT = re.compile(r"(/\*.*?\*/)", re.S)
FONT = re.compile(r"((?:\bfont|@const\s+\w*FONT\w*)\s*:[^;{}]*?\s)(\d+(?:\.\d+)?)(?:px)?(\s*;)")
# Properties that are lengths, and constants that hold one or two of them.
LENGTH = re.compile(r"((?<![\w-])(?:[\w-]*(?:margin|padding)(?:-(?:left|right|top|bottom))?|(?:[\w-]+-)?(?:size|offset|width|thickness)|span)\s*:)([^;{}]*)(?=;)")
CONST = re.compile(r"(@const\s+\w+\s*:)(\s*-?\d+(?:\.\d+)?px(?:\s+-?\d+(?:\.\d+)?px)?\s*)(?=;)")
IMAGE = re.compile(r"([\w-]*pixmap\s*:\s*\S+\s)(\s*\d+(?:px)?\s+\d+(?:px)?\s*)(?=;)")
NUMBER = re.compile(r"(?<![\w.$%-])(-?\d+(?:\.\d+)?)(?:px)?(?![\w.%])")


def number(m):
    v = float(m[1])
    return m[0] if v in (0, -1) else "%gmm" % (v / 10)


def lengths(m):
    return m[1] + NUMBER.sub(number, m[2])


def font(m):
    return "%s%gmm%s" % (m[1], float(m[2]) / 10, m[3])


files = 0
for d in DIRS:
    for css in sorted(pathlib.Path(sys.argv[1]).glob("*/meegotouch/%s/**/*.css" % d)):
        old = css.read_text(encoding="latin-1")
        parts = COMMENT.split(old)
        for i in range(0, len(parts), 2):
            s = FONT.sub(font, parts[i])
            for r in (LENGTH, CONST, IMAGE):
                s = r.sub(lengths, s)
            parts[i] = s
        new = "".join(parts)
        if new != old:
            css.write_text(new, encoding="latin-1")
            files += 1
print(files, "styles in mm")
