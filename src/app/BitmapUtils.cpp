// SPDX-License-Identifier: GPL-3.0-or-later
#include "BitmapUtils.h"

#include <Bitmap.h>
#include <DataIO.h>
#include <Font.h>
#include <TranslationUtils.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

BBitmap*
RoundBitmap(const BBitmap* source)
{
	if (source == nullptr || !source->IsValid())
		return nullptr;
	BRect bounds = source->Bounds();
	BBitmap* round = new BBitmap(bounds, B_RGBA32);
	if (!round->IsValid() || round->ImportBits(source) != B_OK) {
		delete round;
		return nullptr;
	}

	int32 width = bounds.IntegerWidth() + 1;
	int32 height = bounds.IntegerHeight() + 1;
	float cx = width / 2.0f, cy = height / 2.0f;
	float radius = std::min(width, height) / 2.0f;
	// Only a real alpha channel is kept; B_RGB32's fourth byte is undefined.
	bool hasAlpha = source->ColorSpace() == B_RGBA32;
	uint8* row = static_cast<uint8*>(round->Bits());
	for (int32 y = 0; y < height; y++, row += round->BytesPerRow()) {
		for (int32 x = 0; x < width; x++) {
			float dx = x + 0.5f - cx, dy = y + 0.5f - cy;
			// Coverage of this pixel by the circle, over a one-pixel edge.
			float coverage = std::clamp(radius - sqrtf(dx * dx + dy * dy) + 0.5f, 0.0f, 1.0f);
			uint8& alpha = row[x * 4 + 3];  // B_RGBA32 is B, G, R, A in memory
			alpha = (uint8)((hasAlpha ? alpha : 255) * coverage);
		}
	}
	return round;
}


BBitmap*
ShrunkBitmap(const BBitmap* source, int32 maxWidth, int32 maxHeight)
{
	if (source == nullptr || !source->IsValid() || maxWidth < 1 || maxHeight < 1)
		return nullptr;
	int32 sw = source->Bounds().IntegerWidth() + 1;
	int32 sh = source->Bounds().IntegerHeight() + 1;
	if (sw <= maxWidth && sh <= maxHeight)
		return nullptr;
	float scale = std::min((float)maxWidth / sw, (float)maxHeight / sh);
	int32 dw = std::max<int32>(1, (int32)lroundf(sw * scale));
	int32 dh = std::max<int32>(1, (int32)lroundf(sh * scale));

	// Read as 4 bytes a pixel (B, G, R, A); other colour spaces converted.
	const BBitmap* from = source;
	BBitmap* converted = nullptr;
	bool hasAlpha = source->ColorSpace() == B_RGBA32;
	if (source->ColorSpace() != B_RGB32 && source->ColorSpace() != B_RGBA32) {
		converted = new BBitmap(source->Bounds(), B_RGBA32);
		if (!converted->IsValid() || converted->ImportBits(source) != B_OK) {
			delete converted;
			return nullptr;
		}
		from = converted;
		hasAlpha = true;
	}
	BBitmap* result = new BBitmap(BRect(0, 0, dw - 1, dh - 1), B_RGBA32);
	if (!result->IsValid()) {
		delete result;
		delete converted;
		return nullptr;
	}

	const uint8* src = static_cast<const uint8*>(from->Bits());
	int32 srcRow = from->BytesPerRow();
	uint8* dst = static_cast<uint8*>(result->Bits());
	int32 dstRow = result->BytesPerRow();
	for (int32 y = 0; y < dh; y++) {
		int32 y0 = (int32)((int64)y * sh / dh);
		int32 y1 = std::max(y0 + 1, (int32)((int64)(y + 1) * sh / dh));
		for (int32 x = 0; x < dw; x++) {
			int32 x0 = (int32)((int64)x * sw / dw);
			int32 x1 = std::max(x0 + 1, (int32)((int64)(x + 1) * sw / dw));
			// Weighted by alpha, so transparent pixels (a sticker's
			// outside) don't darken the edge.
			uint64 b = 0, g = 0, r = 0, a = 0;
			uint32 count = 0;
			for (int32 sy = y0; sy < y1; sy++) {
				const uint8* p = src + (int64)sy * srcRow + x0 * 4;
				for (int32 sx = x0; sx < x1; sx++, p += 4) {
					uint32 alpha = hasAlpha ? p[3] : 255;
					b += p[0] * alpha;
					g += p[1] * alpha;
					r += p[2] * alpha;
					a += alpha;
					count++;
				}
			}
			uint8* q = dst + (int64)y * dstRow + x * 4;
			if (a == 0) {
				q[0] = q[1] = q[2] = q[3] = 0;
				continue;
			}
			q[0] = (uint8)(b / a);
			q[1] = (uint8)(g / a);
			q[2] = (uint8)(r / a);
			q[3] = (uint8)(a / count);
		}
	}
	delete converted;
	return result;
}


BBitmap*
FitBitmap(BBitmap* bitmap, int32 maxWidth, int32 maxHeight, bool* shrunk)
{
	if (shrunk != nullptr)
		*shrunk = false;
	BBitmap* small = ShrunkBitmap(bitmap, maxWidth, maxHeight);
	if (small == nullptr)
		return bitmap;
	delete bitmap;
	if (shrunk != nullptr)
		*shrunk = true;
	return small;
}


BBitmap*
RoundAvatar(const char* path, const std::string& preview, int32 maxSide)
{
	BBitmap* square = nullptr;
	if (path != nullptr && path[0] != '\0')
		square = BTranslationUtils::GetBitmap(path);
	else if (!preview.empty()) {
		BMemoryIO io(preview.data(), preview.size());
		square = BTranslationUtils::GetBitmap(&io);
	}
	if (square != nullptr && maxSide > 0)
		square = FitBitmap(square, maxSide, maxSide);
	BBitmap* round = RoundBitmap(square);
	delete square;
	return round;
}


BString
SizeText(int64 bytes)
{
	char text[32];
	if (bytes < 1024)
		snprintf(text, sizeof(text), "%d bytes", (int)bytes);
	else if (bytes < 1024 * 1024)
		snprintf(text, sizeof(text), "%.0f KB", bytes / 1024.0);
	else if (bytes < 1024LL * 1024 * 1024)
		snprintf(text, sizeof(text), "%.1f MB", bytes / (1024.0 * 1024));
	else
		snprintf(text, sizeof(text), "%.2f GB", bytes / (1024.0 * 1024 * 1024));
	return text;
}


bool
CanDrawEmoji(const BFont& font, const char* emoji)
{
#ifdef APP_COSMOE
	// Hokku's GetHasGlyphs looks at the font alone, not at the fallbacks
	// that draw emoji (fontconfig's): look for the emoji font itself.
	(void)font;
	(void)emoji;
	int32 count = count_font_families();
	for (int32 i = 0; i < count; i++) {
		font_family family;
		if (get_font_family(i, &family) == B_OK && strcmp(family, "Noto Color Emoji") == 0)
			return true;
	}
	return false;
#else
	bool has[1] = {false};
	font.GetHasGlyphs(emoji, 1, has);
	return has[0];
#endif
}


bool
HaveEmojiFont(const BFont& font)
{
	// 😀 🥳 🍕 🚀
	static const char* const kSamples[] = {"\xF0\x9F\x98\x80", "\xF0\x9F\xA5\xB3",
		"\xF0\x9F\x8D\x95", "\xF0\x9F\x9A\x80"};
	for (const char* emoji : kSamples)
		if (!CanDrawEmoji(font, emoji))
			return false;
	return true;
}
