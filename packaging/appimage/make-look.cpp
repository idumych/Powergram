// SPDX-License-Identifier: GPL-3.0-or-later
// Writes the AppImage's own look: Hokku's "fonts" and "appearance" settings
// from a Power Theme theme.settings file (here Renku's), for Hokku to use
// while the user has chosen no look of their own (COSMOE_DEFAULT_APPEARANCE,
// set by AppRun). Run at build time against the Hokku the AppImage bundles:
//
//   make-look THEME.settings OUT_DIR CONTROL_LOOK
//
// CONTROL_LOOK is named from Hokku's add-ons folder ("control_look/
// FlatControlLook"). Of a font's alternatives ("IBM Plex Sans | Noto Sans")
// the first is taken: the AppImage bundles it.
#include <File.h>
#include <InterfaceDefs.h>
#include <Message.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

static const struct { const char* name; color_which which; } kColors[] = {
#define C(n) { #n, n }
	C(B_PANEL_BACKGROUND_COLOR), C(B_PANEL_TEXT_COLOR),
	C(B_DOCUMENT_BACKGROUND_COLOR), C(B_DOCUMENT_TEXT_COLOR),
	C(B_CONTROL_BACKGROUND_COLOR), C(B_CONTROL_TEXT_COLOR),
	C(B_CONTROL_BORDER_COLOR), C(B_CONTROL_HIGHLIGHT_COLOR),
	C(B_CONTROL_MARK_COLOR), C(B_NAVIGATION_BASE_COLOR),
	C(B_KEYBOARD_NAVIGATION_COLOR), C(B_NAVIGATION_PULSE_COLOR),
	C(B_SHINE_COLOR), C(B_SHADOW_COLOR),
	C(B_MENU_BACKGROUND_COLOR), C(B_MENU_SELECTED_BACKGROUND_COLOR),
	C(B_MENU_ITEM_TEXT_COLOR), C(B_MENU_SELECTED_ITEM_TEXT_COLOR),
	C(B_MENU_SELECTED_BORDER_COLOR),
	C(B_WINDOW_TAB_COLOR), C(B_WINDOW_TEXT_COLOR),
	C(B_WINDOW_INACTIVE_TAB_COLOR), C(B_WINDOW_INACTIVE_TEXT_COLOR),
	C(B_WINDOW_BORDER_COLOR), C(B_WINDOW_INACTIVE_BORDER_COLOR),
	C(B_LIST_BACKGROUND_COLOR), C(B_LIST_SELECTED_BACKGROUND_COLOR),
	C(B_LIST_ITEM_TEXT_COLOR), C(B_LIST_SELECTED_ITEM_TEXT_COLOR),
	C(B_SCROLL_BAR_THUMB_COLOR), C(B_LINK_TEXT_COLOR), C(B_LINK_HOVER_COLOR),
	C(B_LINK_VISITED_COLOR), C(B_LINK_ACTIVE_COLOR), C(B_STATUS_BAR_COLOR),
	C(B_SUCCESS_COLOR), C(B_FAILURE_COLOR), C(B_DESKTOP_COLOR),
	{ "B_TOOLTIP_BACKGROUND_COLOR", B_TOOL_TIP_BACKGROUND_COLOR },
	{ "B_TOOLTIP_TEXT_COLOR", B_TOOL_TIP_TEXT_COLOR },
#undef C
};

static std::string
Trim(std::string s)
{
	size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
	return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}

// "IBM Plex Sans | Noto Sans" -> "IBM Plex Sans"
static std::string
First(const std::string& s)
{
	return Trim(s.substr(0, s.find('|')));
}

struct Font { std::string family, style; float size = 0; };

// "IBM Plex Sans | Noto Sans, SemiBold | Bold, 12"
static bool
ParseFont(const std::string& value, Font& font)
{
	size_t c1 = value.find(','), c2 = value.find(',', c1 + 1);
	if (c1 == std::string::npos || c2 == std::string::npos)
		return false;
	font.family = First(value.substr(0, c1));
	font.style = First(value.substr(c1 + 1, c2 - c1 - 1));
	font.size = atof(value.substr(c2 + 1).c_str());
	return !font.family.empty() && font.size > 0;
}

static int32
ColorToInt32(rgb_color color)
{
	int32 value = 0;
	uint8* bytes = reinterpret_cast<uint8*>(&value);
	bytes[0] = color.red; bytes[1] = color.green; bytes[2] = color.blue;
	bytes[3] = color.alpha;
	return value;
}

static bool
Write(const BMessage& message, const std::string& path)
{
	BFile file(path.c_str(), B_WRITE_ONLY | B_CREATE_FILE | B_ERASE_FILE);
	return file.InitCheck() == B_OK && message.Flatten(&file) == B_OK;
}

int
main(int argc, char** argv)
{
	if (argc != 4) {
		fprintf(stderr, "usage: make-look THEME.settings OUT_DIR CONTROL_LOOK\n");
		return 2;
	}
	FILE* in = fopen(argv[1], "r");
	if (in == NULL) {
		perror(argv[1]);
		return 1;
	}
	BMessage appearance('asap'), fonts('asfn');
	Font plain, bold, fixed, menu;
	int colors = 0;
	char line[512];
	while (fgets(line, sizeof(line), in) != NULL) {
		std::string text = Trim(line);
		size_t eq = text.find('=');
		if (text.empty() || text[0] == '#' || eq == std::string::npos)
			continue;
		std::string key = Trim(text.substr(0, eq)), value = Trim(text.substr(eq + 1));
		if (key.compare(0, 6, "color ") == 0) {
			std::string name = Trim(key.substr(6));
			unsigned rgb;
			if (value.size() != 7 || value[0] != '#'
				|| sscanf(value.c_str() + 1, "%x", &rgb) != 1) {
				fprintf(stderr, "make-look: bad colour %s\n", text.c_str());
				return 1;
			}
			bool known = false;
			for (const auto& c : kColors) {
				if (name != c.name)
					continue;
				char field[16];
				snprintf(field, sizeof(field), "color%d", (int)c.which);
				appearance.AddInt32(field, ColorToInt32(make_color(rgb >> 16,
					(rgb >> 8) & 0xff, rgb & 0xff)));
				known = true;
				colors++;
			}
			if (!known)
				fprintf(stderr, "make-look: %s isn't a colour Hokku knows, left out\n",
					name.c_str());
		} else if (key == "font plain") {
			ParseFont(value, plain);
		} else if (key == "font bold") {
			ParseFont(value, bold);
		} else if (key == "font fixed") {
			ParseFont(value, fixed);
		} else if (key == "font menu") {
			ParseFont(value, menu);
		}
	}
	fclose(in);
	if (colors == 0 || plain.size == 0 || bold.size == 0 || fixed.size == 0
		|| menu.size == 0) {
		fprintf(stderr, "make-look: %s lacks colours or fonts\n", argv[1]);
		return 1;
	}

	const Font* each[] = { &plain, &bold, &fixed };
	const char* names[] = { "plain", "bold", "fixed" };
	for (int i = 0; i < 3; i++) {
		std::string prefix(names[i]);
		fonts.AddString((prefix + " family").c_str(), each[i]->family.c_str());
		fonts.AddString((prefix + " style").c_str(), each[i]->style.c_str());
		fonts.AddFloat((prefix + " size").c_str(), each[i]->size);
	}
	appearance.AddString("font family", menu.family.c_str());
	appearance.AddString("font style", menu.style.c_str());
	appearance.AddFloat("font size", menu.size);
	appearance.AddString("control look", argv[3]);

	std::string dir(argv[2]);
	if (!Write(fonts, dir + "/fonts") || !Write(appearance, dir + "/appearance")) {
		fprintf(stderr, "make-look: can't write to %s\n", argv[2]);
		return 1;
	}
	printf("make-look: %d colours, %s %s, control look %s\n", colors,
		plain.family.c_str(), plain.style.c_str(), argv[3]);
	return 0;
}
