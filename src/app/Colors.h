// SPDX-License-Identifier: GPL-3.0-or-later
// Text in the theme's highlight colour (names, links, "typing…") kept
// readable on themes whose highlight is close to the background.
#pragma once

#include <InterfaceDefs.h>

#include "../core/Contrast.h"

// `color` for text on `background`, moved toward `text` as far as needed.
inline rgb_color
ReadableColor(rgb_color color, rgb_color background, rgb_color text)
{
	pp::Rgb c = pp::Readable({color.red, color.green, color.blue},
		{background.red, background.green, background.blue},
		{text.red, text.green, text.blue});
	return make_color(c.r, c.g, c.b);
}

// White for text on a coloured badge, or black if the badge is too light.
inline rgb_color
TextOn(rgb_color background)
{
	rgb_color white = make_color(255, 255, 255);
	return ReadableColor(white, background, white);
}
