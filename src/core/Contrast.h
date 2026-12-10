// SPDX-License-Identifier: GPL-3.0-or-later
// Keeping coloured text readable whatever the system colours are: themes
// (Power Theme's, old ZETA ones) can set a highlight colour close to the
// list background, and names and links drawn in it then disappear.
#pragma once

#include <cstdint>

namespace pp {

struct Rgb {
	uint8_t r, g, b;
};

// WCAG's contrast ratio, 1 (same) to 21 (black on white).
double ContrastRatio(Rgb a, Rgb b);

// `color` if it reads well enough on `background`; otherwise `color` moved
// toward `text` (the theme's text colour for that background) just far
// enough, and black or white if even `text` doesn't. 3:1 is WCAG's
// minimum for bold and large text: themes keep their colour where usable.
Rgb Readable(Rgb color, Rgb background, Rgb text, double minRatio = 3.0);

}  // namespace pp
