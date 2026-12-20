// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <String.h>

#include <string>

class BBitmap;
class BFont;

// A B_RGBA32 copy of `source` cut to the inscribed circle (soft edge), for
// avatars and round video messages: R1/beta6 has no BView::ClipToEllipse,
// so the shape goes into the alpha channel; draw it with B_OP_ALPHA.
// Returns nullptr on failure; the caller owns the result.
BBitmap* RoundBitmap(const BBitmap* source);

// A B_RGBA32 copy of `source` shrunk to fit in maxWidth x maxHeight, its
// shape kept, each pixel the average of those it covers; nullptr if it
// fits already (or on failure). Decoded pictures are kept at the size
// they're drawn: a photo at Telegram's 800 px, drawn at 400, took four
// times the memory.
BBitmap* ShrunkBitmap(const BBitmap* source, int32 maxWidth, int32 maxHeight);

// `bitmap` itself if it fits in maxWidth x maxHeight, else a shrunk copy
// (`bitmap` is deleted). Sets `*shrunk` if it was shrunk.
BBitmap* FitBitmap(BBitmap* bitmap, int32 maxWidth, int32 maxHeight,
	bool* shrunk = nullptr);

// An avatar: the picture at `path`, else its JPEG `preview`, decoded and
// cut round, at most `maxSide` pixels across (0: as it is). nullptr if
// neither decodes; the caller owns the result.
BBitmap* RoundAvatar(const char* path, const std::string& preview, int32 maxSide = 0);

// "340 KB", "1.2 MB": file sizes as Tracker shows them.
BString SizeText(int64 bytes);

// Whether `emoji` (its first character) draws with `font`, emoji fonts
// falling back included, rather than as an empty box. On Haiku, Renku and
// V\OS app_server falls back to Noto Emoji (monochrome) or, on Renku,
// Noto Color Emoji; on Linux, fontconfig's colour emoji font.
bool CanDrawEmoji(const BFont& font, const char* emoji);

// Whether an emoji font is there for `font` to fall back to: a few emoji
// that only emoji fonts have (Noto Sans Symbols 2 has some, such as 😀,
// and drew those while the rest were empty boxes on VitruvianOS).
bool HaveEmojiFont(const BFont& font);
