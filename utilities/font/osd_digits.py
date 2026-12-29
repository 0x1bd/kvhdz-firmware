#!/usr/bin/env python3
"""Writes src/record/osd_digits_font.h, the glyphs that the battery log can read.

Get the .mcm files from resources/osd/2 of https://github.com/betaflight/betaflight-configurator, then:
    osd_digits.py default.mcm betaflight.mcm ... > src/record/osd_digits_font.h
"""

import sys
from pathlib import Path

SYMBOLS = [ord(c) for c in "0123456789."] + [0x06, 0x9A, 0x07]  # and V, A, mAh
ROWS = 18
LINES = 64  # for each character, 4 pixels each, the last 10 are not used

HEAD = """\
// The glyphs 0-9 . V A mAh of the fonts of Betaflight, https://github.com/betaflight/betaflight-configurator
// (resources/osd/2), written by utilities/font/osd_digits.py
// This file is under the GNU General Public License v3.0, https://www.gnu.org/licenses/gpl-3.0.txt
#pragma once

#include <stdint.h>

#define FONTS  %d
#define GLYPHS %d

// clang-format off
// 18 rows of 12 pixels, 2 bits each: 0 = black, 2 = white, others = clear
static const uint32_t font_glyphs[FONTS][GLYPHS][18] = {"""


def read_font(path):
    lines = Path(path).read_text().split()
    if lines[0] != "MAX7456" or len(lines) < 1 + 256 * LINES:
        sys.exit(f"{path} is not a font for the MAX7456")
    for symbol in SYMBOLS:
        glyph = lines[1 + symbol * LINES :]
        yield [int("".join(glyph[3 * row : 3 * row + 3]), 2) for row in range(ROWS)]


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    print(HEAD % (len(sys.argv) - 1, len(SYMBOLS)))
    for path in sys.argv[1:]:
        print(f"    {{ // {Path(path).stem}")
        for glyph in read_font(path):
            print("        {" + ", ".join(f"0x{row:06X}" for row in glyph) + "},")
        print("    },")
    print("};\n// clang-format on")


main()
