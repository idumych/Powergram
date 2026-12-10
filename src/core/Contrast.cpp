// SPDX-License-Identifier: GPL-3.0-or-later
#include "Contrast.h"

#include <cmath>

namespace pp {

static double
Luminance(Rgb c)
{
	auto channel = [](uint8_t v) {
		double s = v / 255.0;
		return s <= 0.03928 ? s / 12.92 : std::pow((s + 0.055) / 1.055, 2.4);
	};
	return 0.2126 * channel(c.r) + 0.7152 * channel(c.g) + 0.0722 * channel(c.b);
}


double
ContrastRatio(Rgb a, Rgb b)
{
	double la = Luminance(a), lb = Luminance(b);
	return la > lb ? (la + 0.05) / (lb + 0.05) : (lb + 0.05) / (la + 0.05);
}


Rgb
Readable(Rgb color, Rgb background, Rgb text, double minRatio)
{
	if (ContrastRatio(color, background) >= minRatio)
		return color;
	// The theme's own text colour, or black or white if that's unreadable too.
	Rgb target = text;
	if (ContrastRatio(target, background) < minRatio) {
		Rgb black = {0, 0, 0}, white = {255, 255, 255};
		target = ContrastRatio(black, background) > ContrastRatio(white, background)
			? black : white;
	}
	for (int step = 1; step <= 16; step++) {
		double t = step / 16.0;
		Rgb mixed = {
			(uint8_t)std::lround(color.r + (target.r - color.r) * t),
			(uint8_t)std::lround(color.g + (target.g - color.g) * t),
			(uint8_t)std::lround(color.b + (target.b - color.b) * t)};
		if (ContrastRatio(mixed, background) >= minRatio)
			return mixed;
	}
	return target;
}

}  // namespace pp
