// SPDX-License-Identifier: GPL-3.0-or-later
#include "MessageView.h"
#include "Colors.h"

#include <Bitmap.h>
#include <File.h>
#include <MessageRunner.h>
#include <IconUtils.h>
#include <Mime.h>
#include <Roster.h>
#include <Clipboard.h>
#include <Cursor.h>
#include <DataIO.h>
#include <ScrollBar.h>
#include <TranslationUtils.h>
#include <Window.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>

#include "BitmapUtils.h"
#include "FileSaving.h"
#include "Messages.h"
#include "StickerPlayer.h"

MessageView::MessageView()
	:
	// B_SCROLL_VIEW_AWARE: we set the scroll bar ourselves. Without it,
	// BScrollView::FrameResized resets the range from our PreferredSize()
	// whenever its height changes, which scrolled the chat to the top.
	BView("messages", B_WILL_DRAW | B_FRAME_EVENTS | B_FULL_UPDATE_ON_RESIZE
		| B_SCROLL_VIEW_AWARE),
	fContentHeight(0),
	fDropTarget(false),
	fAtEnd(true),
	fRelayouting(false),
	fLastHeight(0)
{
	// Draw paints the background itself: without a view colour app_server
	// doesn't erase what's redrawn first, which made redraws (and animated
	// stickers) blink.
	SetViewColor(B_TRANSPARENT_COLOR);
	SetTextScale(1.0f);
}


// Decoded images are kept at up to this many times the size they're
// drawn: enough for a scaled screen, and a photo at Telegram's 800 px drawn
// at 400 takes about half its full size.
static const float kOversample = 1.5f;
// At most this much of them, least recently drawn dropped first: a count
// (150) let full-size photos and stickers take 200 MB.
static const size_t kBitmapBudget = 32 * 1024 * 1024;
static const size_t kMaxBitmaps = 600;   // entries, undecodable ones too
// The timer that redraws the animated stickers on screen.
static const uint32 kMsgAnimationTick = 'mvat';


void
MessageView::MessageReceived(BMessage* message)
{
	if (message->what == kMsgAnimationTick) {
		_AnimationTick();
		return;
	}
	if (message->what == B_COLORS_UPDATED) {
		// The window recolours what Haiku doesn't (text typed in fields).
		BView::MessageReceived(message);
		if (Window() != nullptr)
			Window()->PostMessage(kMsgColorsChanged);
		Invalidate();
		return;
	}
	if (message->what == B_COPY) {
		BString text = SelectedText();
		if (!text.IsEmpty() && be_clipboard->Lock()) {
			be_clipboard->Clear();
			be_clipboard->Data()->AddData("text/plain", B_MIME_TYPE, text.String(),
				text.Length());
			be_clipboard->Commit();
			be_clipboard->Unlock();
		}
		return;
	}
	if (message->what == B_SELECT_ALL) {
		// The whole message the selection is in.
		int32 i = _IndexOf(fSelId);
		if (i >= 0)
			_SetSelection(fSelId, 0, (int32)_MeasureRow(fRows[i]).widths.size());
		return;
	}
	entry_ref directory;
	BString name;
	if (fDraggedTextId != 0 && DropTarget(message, &directory, &name)) {
		// Selected text dropped on Tracker: saved as a text file.
		BMessage save(kMsgSaveClipping);
		save.AddInt64("message_id", fDraggedTextId);
		save.AddString("text", fDraggedText);
		save.AddRef("directory", &directory);
		save.AddString("name", name);
		Window()->PostMessage(&save);
		fDraggedTextId = 0;
		return;
	}
	if (fDraggedMedia != 0 && DropTarget(message, &directory, &name)) {
		// A photo or file dropped on Tracker: saved where it made a file.
		BMessage save(kMsgSaveFile);
		save.AddInt64("message_id", fDraggedMedia);
		save.AddRef("directory", &directory);
		save.AddString("name", name);
		Window()->PostMessage(&save);
		fDraggedMedia = 0;
		return;
	}
	if (message->what == B_SIMPLE_DATA && message->HasRef("refs")) {
		// Files dropped from Tracker: the window sends them to the chat.
		fDropTarget = false;
		Invalidate();
		Window()->PostMessage(message);
		return;
	}
	BView::MessageReceived(message);
}


void
MessageView::MouseMoved(BPoint where, uint32 transit, const BMessage* drag)
{
	// The selection pressed and moved: dragged out as text, which Tracker
	// saves as a file (with where it came from) and other apps take as text.
	if (fPendingTextDrag && (std::fabs(where.x - fPressPoint.x) > 4
			|| std::fabs(where.y - fPressPoint.y) > 4)) {
		fPendingTextDrag = false;
		int32 i = _IndexOf(fSelId);
		BString text = SelectedText(fSelId);
		if (i >= 0 && !text.IsEmpty()) {
			// Named after its first words, as Tracker names clippings.
			BString name = text;
			name.ReplaceAll('\n', ' ');
			name.ReplaceAll('/', '-');
			if (name.CountChars() > 40) {
				name.TruncateChars(40);
				name << B_UTF8_ELLIPSIS;
			}
			BMessage drag = FileDragMessage(name.String(), "text/plain");
			drag.AddData("text/plain", B_MIME_TYPE, text.String(), text.Length());
			DragMessage(&drag, _TextFrame(i) & Bounds());
			// Only this drag's answer counts: an earlier one dropped nowhere
			// never got one.
			fDraggedTextId = fSelId;
			fDraggedText = text;
			fDraggedMedia = 0;
		}
		return;
	}
	// A photo or file pressed and moved: dragged out, to Tracker.
	if (fPendingMedia != 0 && (std::fabs(where.x - fPressPoint.x) > 4
			|| std::fabs(where.y - fPressPoint.y) > 4)) {
		int32 i = _IndexOf(fPendingMedia);
		// A sponsored message's media isn't dragged out
		if (i >= 0 && !fRows[i].sponsored) {
			const MessageRow& row = fRows[i];
			BMessage drag = FileDragMessage(SuggestedFileName(row).String(),
				row.fileType.IsEmpty() ? B_FILE_MIME_TYPE : row.fileType.String());
			DragMessage(&drag, fLayout[i].media & Bounds());
			fDraggedMedia = row.id;
			fDraggedTextId = 0;
		}
		fPendingMedia = 0;
		return;
	}
	// Drop feedback: an outline round the chat while files hover over it.
	if (fSelecting) {
		int32 i = _IndexOf(fSelId);
		if (i >= 0)
			_SetSelection(fSelId, fSelAnchor, _CharAt(i, where));
		return;
	}
	// An I-beam over text, a hand over links and replies; who reacted over
	// a reaction.
	int cursor = 0;
	const char* tip = nullptr;
	if (drag == nullptr && transit != B_EXITED_VIEW && transit != B_OUTSIDE_VIEW) {
		for (size_t i = 0; i < fLayout.size() && cursor == 0; i++) {
			if (!fLayout[i].bubble.Contains(where))
				continue;
			for (const Layout::Link& link : fLayout[i].links)
				if (link.frame.Contains(where))
					cursor = 2;
			if (fLayout[i].reply.Contains(where))
				cursor = 2;
			for (size_t k = 0; k < fLayout[i].reactions.size()
					&& k < fRows[i].reactions.size(); k++)
				if (fLayout[i].reactions[k].Contains(where)
					&& !fRows[i].reactions[k].who.IsEmpty())
					tip = fRows[i].reactions[k].who.String();
			if (cursor == 0 && _TextFrame(i).Contains(where))
				cursor = 1;
		}
	}
	if (tip == nullptr ? fTip.Length() > 0 : fTip != tip) {
		fTip = tip;
		HideToolTip();
		SetToolTip(tip);
	}
	if (cursor != fCursor) {
		fCursor = cursor;
		BCursor shape(cursor == 1 ? B_CURSOR_ID_I_BEAM
			: cursor == 2 ? B_CURSOR_ID_FOLLOW_LINK : B_CURSOR_ID_SYSTEM_DEFAULT);
		SetViewCursor(&shape);
	}
	bool target = drag != nullptr && drag->HasRef("refs")
		&& transit != B_EXITED_VIEW && transit != B_OUTSIDE_VIEW && !fRows.empty();
	if (target != fDropTarget) {
		fDropTarget = target;
		Invalidate();
	}
	BView::MouseMoved(where, transit, drag);
}


void
MessageView::DetachedFromWindow()
{
	_ClearBitmaps();
	_ClearPlayers();
	BView::DetachedFromWindow();
}


void
MessageView::_ClearBitmaps()
{
	for (auto& [key, cached] : fBitmaps)
		delete cached.bitmap;
	fBitmaps.clear();
	fBitmapOrder.clear();
	fBitmapBytes = 0;
	for (auto& [key, bitmap] : fIcons)
		delete bitmap;
	fIcons.clear();
}


// The frame of an animated sticker due now, drawn in `box`; nullptr when it
// can't be played (the still image or emoji are drawn instead).
const BBitmap*
MessageView::_StickerFrame(const MessageRow& row, BRect box)
{
	std::string key = row.animationPath.String();
	auto it = fPlaying.find(key);
	if (it == fPlaying.end()) {
		Playing playing;
		playing.player = row.animationFormat == StickerPlayer::kMp4
			? OpenGifPlayer(row.animationPath)
			: StickerPlayer::Open(row.animationPath, row.animationFormat);
		it = fPlaying.emplace(key, playing).first;
	}
	Playing& playing = it->second;
	if (playing.player == nullptr)
		return nullptr;
	bigtime_t now = system_time();
	playing.lastDrawn = now;
	// Where it's on screen (the same sticker can be there more than once).
	auto spot = std::find_if(playing.spots.begin(), playing.spots.end(),
		[&](const Playing::Spot& s) { return s.frame == box; });
	if (spot != playing.spots.end())
		spot->background = fStickerBackground;
	else {
		playing.spots.push_back({box, fStickerBackground});
		if (playing.spots.size() > 8)
			playing.spots.erase(playing.spots.begin());
	}
	// The timer goes as fast as the fastest sticker on screen (at most 60
	// frames a second).
	bigtime_t interval = std::max<bigtime_t>(playing.player->FrameInterval(), 16666);
	if (fAnimationRunner == nullptr || interval < fAnimationInterval) {
		delete fAnimationRunner;
		BMessage tick(kMsgAnimationTick);
		fAnimationRunner = new BMessageRunner(BMessenger(this), &tick, interval);
		fAnimationInterval = interval;
	}
	return playing.player->Frame(box.IntegerWidth() + 1, box.IntegerHeight() + 1, now);
}


void
MessageView::_AnimationTick()
{
	bigtime_t now = system_time();
	BRect visible = Bounds();
	bool any = false;
	for (auto it = fPlaying.begin(); it != fPlaying.end();) {
		Playing& playing = it->second;
		// Not drawn for a few seconds (scrolled away, another chat): drop it.
		if (now - playing.lastDrawn > 3000000) {
			delete playing.player;
			it = fPlaying.erase(it);
			continue;
		}
		if (playing.player != nullptr) {
			for (const Playing::Spot& spot : playing.spots) {
				if (!spot.frame.Intersects(visible))
					continue;
				any = true;
				// Under the floating buttons or a drop highlight: a normal
				// redraw, which draws those over it.
				if (fDropTarget || spot.frame.Intersects(_JumpButtonFrame())
					|| spot.frame.Intersects(_MentionButtonFrame())) {
					Invalidate(spot.frame);
					continue;
				}
				_DrawStickerSpot(playing, spot, now);
			}
		}
		++it;
	}
	if (!any) {
		// Nothing on screen plays. Players kept until the timer was next
		// needed held their files and decoders for as long as nothing
		// animated was drawn: they go now, except ones drawn a moment ago
		// (a redraw may be about to put them back on screen), for which
		// the timer runs on until they go too.
		bool recent = false;
		for (auto it = fPlaying.begin(); it != fPlaying.end();) {
			if (now - it->second.lastDrawn < 500000) {
				recent = true;
				++it;
				continue;
			}
			delete it->second.player;
			it = fPlaying.erase(it);
		}
		if (!recent) {
			// The timer stops until one is drawn again.
			delete fAnimationRunner;
			fAnimationRunner = nullptr;
			fAnimationInterval = 0;
		}
	}
}


// One sticker frame at its spot: composed off screen on its background,
// then copied over what's there.
void
MessageView::_DrawStickerSpot(Playing& playing, const Playing::Spot& spot, bigtime_t now)
{
	int32 width = spot.frame.IntegerWidth() + 1;
	int32 height = spot.frame.IntegerHeight() + 1;
	const BBitmap* frame = playing.player->Frame(width, height, now);
	if (frame == nullptr)
		return;
	// Drawn this way it's still on screen: the tick mustn't drop it.
	playing.lastDrawn = now;
	if (fCompose == nullptr || fCompose->Bounds().IntegerWidth() + 1 < width
		|| fCompose->Bounds().IntegerHeight() + 1 < height) {
		delete fCompose;
		fCompose = new BBitmap(BRect(0, 0, width - 1, height - 1), B_BITMAP_ACCEPTS_VIEWS,
			B_RGBA32);
		fComposeView = new BView(fCompose->Bounds(), "compose", B_FOLLOW_NONE, 0);
		fCompose->AddChild(fComposeView);
	}
	BRect area(0, 0, width - 1, height - 1);
	if (!fCompose->Lock())
		return;
	fComposeView->SetDrawingMode(B_OP_COPY);
	fComposeView->SetHighColor(spot.background);
	fComposeView->FillRect(area);
	fComposeView->SetDrawingMode(B_OP_ALPHA);
	fComposeView->SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);
	fComposeView->DrawBitmap(frame, frame->Bounds(), area, B_FILTER_BITMAP_BILINEAR);
	fComposeView->Sync();
	fCompose->Unlock();
	PushState();
	SetDrawingMode(B_OP_COPY);
	DrawBitmap(fCompose, area, spot.frame);
	PopState();
}


void
MessageView::_ClearPlayers()
{
	delete fAnimationRunner;
	fAnimationRunner = nullptr;
	fAnimationInterval = 0;
	for (auto& [key, playing] : fPlaying)
		delete playing.player;
	fPlaying.clear();
	delete fCompose;   // and its view
	fCompose = nullptr;
	fComposeView = nullptr;
}


BBitmap*
MessageView::_Cached(const std::string& key, bool* found, bool* shrunk)
{
	auto it = fBitmaps.find(key);
	*found = it != fBitmaps.end();
	if (!*found)
		return nullptr;
	fBitmapOrder.splice(fBitmapOrder.begin(), fBitmapOrder, it->second.order);
	if (shrunk != nullptr)
		*shrunk = it->second.shrunk;
	return it->second.bitmap;
}


void
MessageView::_Uncache(const std::string& key)
{
	auto it = fBitmaps.find(key);
	if (it == fBitmaps.end())
		return;
	if (it->second.bitmap != nullptr) {
		fBitmapBytes -= it->second.bitmap->BitsLength();
		delete it->second.bitmap;
	}
	fBitmapOrder.erase(it->second.order);
	fBitmaps.erase(it);
}


void
MessageView::_Cache(const std::string& key, BBitmap* bitmap, bool shrunk)
{
	_Uncache(key);
	fBitmapOrder.push_front(key);
	fBitmaps[key] = {bitmap, fBitmapOrder.begin(), shrunk};
	if (bitmap != nullptr)
		fBitmapBytes += bitmap->BitsLength();
	// The newest two stay whatever their size: a round copy's square was
	// used just before it, and the caller draws what it was given.
	while (fBitmapOrder.size() > 2
		&& (fBitmapBytes > kBitmapBudget || fBitmapOrder.size() > kMaxBitmaps)) {
		std::string oldest = fBitmapOrder.back();
		_Uncache(oldest);
	}
}


BBitmap*
MessageView::_Bitmap(const MessageRow& row, BRect box, bool* blurred, bool round)
{
	if (round) {
		// A round copy, cached next to the square one.
		BBitmap* square = _Bitmap(row, box, blurred, false);
		if (square == nullptr)
			return nullptr;
		std::string key = (!*blurred ? std::string(row.imagePath.String())
			: "mini:" + std::to_string(std::hash<std::string>()(row.minithumbnail))) + "#round";
		bool found;
		if (BBitmap* cached = _Cached(key, &found))
			return cached;
		BBitmap* bitmap = RoundBitmap(square);
		if (bitmap != nullptr)
			_Cache(key, bitmap, false);
		return bitmap;
	}

	// The downloaded image if there is one, else the inline preview. Decoded
	// once through the Translation Kit (JPEG, PNG, WebP...) and cached.
	*blurred = false;
	std::string key;
	if (!row.imagePath.IsEmpty())
		key = row.imagePath.String();
	else if (!row.minithumbnail.empty()) {
		// By content: message ids repeat between chats.
		key = "mini:" + std::to_string(std::hash<std::string>()(row.minithumbnail));
		*blurred = true;
	} else
		return nullptr;

	bool found, shrunk = false;
	if (BBitmap* cached = _Cached(key, &found, &shrunk)) {
		// Kept smaller than the file, for a box that has since grown (a
		// wider window, larger text) past it: decoded again, below.
		if (!shrunk || cached->Bounds().Width() >= box.Width()
			|| cached->Bounds().Height() >= box.Height())
			return cached;
		_Uncache(key);
		_Uncache(key + "#round");
	}

	BBitmap* bitmap;
	if (*blurred) {
		BMemoryIO io(row.minithumbnail.data(), row.minithumbnail.size());
		bitmap = BTranslationUtils::GetBitmap(&io);
	} else
		bitmap = BTranslationUtils::GetBitmap(row.imagePath.String());
	if (bitmap == nullptr) {
		if (!*blurred && !row.minithumbnail.empty()) {
			// The file didn't decode: fall back to the preview.
			MessageRow copy = row;
			copy.imagePath = "";
			return _Bitmap(copy, box, blurred, false);
		}
		return nullptr;
	}
	bitmap = FitBitmap(bitmap, std::max<int32>(1, (int32)ceilf((box.Width() + 1) * kOversample)),
		std::max<int32>(1, (int32)ceilf((box.Height() + 1) * kOversample)), &shrunk);
	_Cache(key, bitmap, shrunk);
	return bitmap;
}


void
MessageView::_DrawMedia(const MessageRow& row, const Layout& l, rgb_color fg,
	float line)
{
	BRect box = l.media;
	if (row.mediaKind == 6) {
		_DrawVoice(row, box, fg, line);
		return;
	}
	if (row.mediaKind == 7) {
		_DrawIcon(row, box, fg);
		return;
	}
	if (row.mediaKind == 8) {
		_DrawFile(row, box, fg, line);
		return;
	}
	bool hidden = (row.spoiler || row.secret) && !fRevealed.count(row.id);
	bool blurred;
	// A hidden spoiler shows only the blurred preview, never the photo; a
	// self-destructing photo shows nothing until it's opened.
	BBitmap* bitmap = nullptr;
	if (hidden && !row.secret) {
		MessageRow preview = row;
		preview.imagePath = "";
		bitmap = _Bitmap(preview, box, &blurred);
	} else if (!hidden)
		bitmap = _Bitmap(row, box, &blurred, row.mediaKind == 5);
	float radius = roundf(line * 0.5f);

	// An animated sticker or a GIF playing: its current frame (a GIF's
	// "GIF" badge would be drawn over by the next frame, so it has none).
	if ((row.mediaKind == 2 || (row.mediaKind == 4 && !hidden))
		&& !row.animationPath.IsEmpty()) {
		if (const BBitmap* frame = _StickerFrame(row, box)) {
			SetDrawingMode(B_OP_ALPHA);
			SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);
			DrawBitmapAsync(frame, frame->Bounds(), box, B_FILTER_BITMAP_BILINEAR);
			return;
		}
	}

	bool emojiDrawable = false;
	if (bitmap == nullptr && row.mediaKind == 2 && !row.emoji.IsEmpty()) {
		// Without an emoji font (Noto Emoji, or Noto Color Emoji where
		// app_server draws colour) the glyph would be an empty box.
		emojiDrawable = row.emoji.CountChars() > 0 && CanDrawEmoji(fPlain, row.emoji.String());
	}
	if (emojiDrawable) {
		// An animated sticker Haiku can't draw: its emoji, large (in the
		// text colour when the font is monochrome).
		BFont big((&fPlain));
		// A whole size: Renku's app_server drops some fallback emoji at
		// fractional sizes (🎉 at 35.7 pt), though GetHasGlyphs says yes.
		big.SetSize(floorf(box.Height() * 0.7f));
		SetFont(&big);
		font_height fh;
		big.GetHeight(&fh);
		SetHighColor(fg);
		DrawString(row.emoji.String(), BPoint(box.left
			+ (box.Width() - big.StringWidth(row.emoji.String())) / 2,
			box.top + (box.Height() + fh.ascent - fh.descent) / 2));
		SetFont((&fPlain));
		return;
	}

	bool round = row.mediaKind == 5;
	if (bitmap != nullptr) {
		SetDrawingMode(row.mediaKind == 2 || round ? B_OP_ALPHA : B_OP_COPY);
		DrawBitmapAsync(bitmap, bitmap->Bounds(), box, B_FILTER_BITMAP_BILINEAR);
		SetDrawingMode(B_OP_ALPHA);
	} else {
		SetHighColor(mix_color(LowColor(), fg, 40));
		if (round)
			FillEllipse(box);
		else
			FillRoundRect(box, radius, radius);
	}

	// Videos: "▶ 0:42" in a dark pill at the top left; GIFs: "GIF".
	if (row.mediaKind >= 3 && !hidden) {
		BString badge;
		if (row.mediaKind == 4)
			badge = "GIF";
		else {
			badge << row.duration / 60 << ":";
			if (row.duration % 60 < 10)
				badge << "0";
			badge << row.duration % 60;
		}
		BFont small((&fPlain));
		small.SetSize(std::max(9.0f, (&fPlain)->Size() * 0.85f));
		SetFont(&small);
		font_height sh;
		small.GetHeight(&sh);
		float h = ceilf(sh.ascent + sh.descent) + 4;
		bool play = row.mediaKind != 4;
		// The play triangle is drawn, not a "▶" glyph: that would come from
		// a fallback font, which Renku's app_server misses at some sizes.
		float triangle = play ? ceilf(sh.ascent * 0.8f) : 0;
		float w = small.StringWidth(badge.String()) + h + (play ? triangle + 4 : 0);
		float inset = round ? box.Width() * 0.15f : radius * 0.6f;
		BRect pill(box.left + inset, box.top + inset, box.left + inset + w, box.top + inset + h);
		SetHighColor(0, 0, 0, 140);
		FillRoundRect(pill, h / 2, h / 2);
		SetHighColor(255, 255, 255);
		float tx = pill.left + h / 2;
		if (play) {
			float top = pill.top + (h - triangle) / 2;
			FillTriangle(BPoint(tx, top), BPoint(tx, top + triangle),
				BPoint(tx + triangle * 0.85f, top + triangle / 2));
			tx += triangle + 4;
		}
		DrawString(badge.String(), BPoint(tx, pill.top + 2 + sh.ascent));
		SetFont((&fPlain));
	}

	if (hidden || bitmap == nullptr) {
		// A dimmed cover with what clicking does.
		if (hidden && bitmap != nullptr) {
			SetHighColor(0, 0, 0, 120);
			FillRect(box);
		}
		const char* label = row.secret ? "Self-destructing photo: click to open"
			: hidden ? "Spoiler: click to show"
			: row.mediaKind == 2 ? (row.imagePath.IsEmpty() && row.emoji.IsEmpty()
				? "Loading sticker…" : "Sticker")
			: row.mediaKind >= 3 ? "Video"
			: "Loading photo…";
		BString text(label);
		(&fPlain)->TruncateString(&text, B_TRUNCATE_END, box.Width() - line);
		SetHighColor(hidden && bitmap != nullptr ? make_color(255, 255, 255) : fg);
		font_height fh;
		GetFontHeight(&fh);
		DrawString(text.String(), BPoint(box.left + (box.Width() - StringWidth(text.String())) / 2,
			box.top + (box.Height() + fh.ascent - fh.descent) / 2));
	}
}


// A voice message: a round play (or stop) button, the waveform, filled
// up to where playback has got, and the length (or the time played).
void
MessageView::_DrawVoice(const MessageRow& row, BRect box, rgb_color fg, float line)
{
	rgb_color accent = ui_color(B_CONTROL_HIGHLIGHT_COLOR);
	bool playing = row.id == fVoiceId;
	float progress = playing ? fVoiceProgress : 0;

	float d = box.Height();
	BRect button(box.left, box.top, box.left + d - 1, box.bottom);
	SetHighColor(accent);
	FillEllipse(button);
	SetHighColor(255, 255, 255);
	BPoint c((button.left + button.right) / 2, (button.top + button.bottom) / 2);
	float s = roundf(d * 0.18f);
	if (playing)
		FillRect(BRect(c.x - s, c.y - s, c.x + s, c.y + s));
	else
		FillTriangle(BPoint(c.x - s * 0.8f, c.y - s * 1.2f), BPoint(c.x - s * 0.8f, c.y + s * 1.2f),
			BPoint(c.x + s * 1.3f, c.y));

	// The length below the bars, so the bars get the full width.
	int32 seconds = playing ? (int32)(row.duration * progress) : row.duration;
	BString time;
	time << seconds / 60 << ":" << (seconds % 60 < 10 ? "0" : "") << seconds % 60;
	BFont small(&fPlain);
	small.SetSize(std::max(9.0f, floorf(fPlain.Size() * 0.85f)));
	font_height sh;
	small.GetHeight(&sh);
	float left = button.right + roundf(line * 0.5f);
	float barsBottom = box.bottom - ceilf(sh.ascent + sh.descent) - 2;
	float barsTop = box.top + 2;
	float barsHeight = barsBottom - barsTop;

	// One bar every 3 pixels, each the loudest level in its stretch.
	const std::string& w = row.waveform;
	int bars = std::max(1, (int)((box.right - left) / 3));
	rgb_color dim = mix_color(accent, LowColor(), 110);
	for (int i = 0; i < bars; i++) {
		int level = 0;
		if (!w.empty()) {
			size_t from = w.size() * i / bars;
			size_t to = std::max(from + 1, w.size() * (i + 1) / bars);
			for (size_t k = from; k < to && k < w.size(); k++)
				level = std::max(level, (int)(unsigned char)w[k]);
		}
		float h = std::max(2.0f, roundf(barsHeight * level / 31.0f));
		float x = left + i * 3;
		SetHighColor((float)i / bars < progress ? accent : dim);
		FillRect(BRect(x, barsBottom - h, x + 1, barsBottom));
	}

	SetFont(&small);
	SetHighColor(mix_color(fg, LowColor(), 160));
	DrawString(time.String(), BPoint(left, box.bottom - sh.descent));
	SetFont(&fPlain);
}


// A Haiku vector icon sent as a file, rendered at the box's size (so it's
// sharp at any text size) by the system's own HVIF renderer.
void
MessageView::_DrawIcon(const MessageRow& row, BRect box, rgb_color fg)
{
	BBitmap* icon = nullptr;
	const char* problem = "Loading icon…";
	if (!row.imagePath.IsEmpty()) {
		int32 side = box.IntegerWidth() + 1;
		std::string key = std::string(row.imagePath.String()) + "@" + std::to_string(side);
		auto it = fIcons.find(key);
		if (it != fIcons.end())
			icon = it->second;
		else {
			BFile file(row.imagePath.String(), B_READ_ONLY);
			off_t size = 0;
			if (file.InitCheck() == B_OK && file.GetSize(&size) == B_OK
				&& size > 0 && size < 1024 * 1024) {
				std::string data(size, '\0');
				if (file.Read(&data[0], size) == size) {
					icon = new BBitmap(BRect(0, 0, side - 1, side - 1), B_RGBA32);
					if (BIconUtils::GetVectorIcon((const uint8*)data.data(), data.size(),
							icon) != B_OK) {
						delete icon;
						icon = nullptr;
					}
				}
			}
			fIcons[key] = icon;  // a file that isn't an icon isn't read again
		}
		if (icon == nullptr)
			problem = "Not a Haiku icon";
	}
	if (icon != nullptr) {
		SetDrawingMode(B_OP_ALPHA);
		DrawBitmapAsync(icon, box.LeftTop());
		return;
	}
	SetHighColor(mix_color(LowColor(), fg, 40));
	FillRoundRect(box, 4, 4);
	BString text(problem);
	fPlain.TruncateString(&text, B_TRUNCATE_END, box.Width() - 4);
	font_height fh;
	fPlain.GetHeight(&fh);
	SetHighColor(fg);
	DrawString(text.String(), BPoint(box.left + (box.Width() - fPlain.StringWidth(text.String())) / 2,
		box.top + (box.Height() + fh.ascent - fh.descent) / 2));
}


// The system's icon for a file type (from the sender's type, else guessed
// from the name), as Tracker would show the file: the type's own icon, the
// one its preferred application gives it, its supertype's, or a plain file.
BBitmap*
MessageView::_TypeIcon(const BString& type, const BString& name, int32 side)
{
	BMimeType mime;
	if (type.IsEmpty() || type == B_FILE_MIME_TYPE || mime.SetTo(type) != B_OK)
		BMimeType::GuessMimeType(name.String(), &mime);
	std::string key = std::string("type:") + (mime.Type() != nullptr ? mime.Type() : "")
		+ "@" + std::to_string(side);
	auto it = fIcons.find(key);
	if (it != fIcons.end())
		return it->second;

	uint8* data = nullptr;
	size_t size = 0;
	status_t status = mime.InitCheck() == B_OK ? mime.GetIcon(&data, &size) : B_ERROR;
	if (status != B_OK && mime.InitCheck() == B_OK) {
		char signature[B_MIME_TYPE_LENGTH];
		BMimeType app;
		if (mime.GetPreferredApp(signature) == B_OK && app.SetTo(signature) == B_OK)
			status = app.GetIconForType(mime.Type(), &data, &size);
	}
	if (status != B_OK && mime.InitCheck() == B_OK) {
		BMimeType super;
		if (mime.GetSupertype(&super) == B_OK)
			status = super.GetIcon(&data, &size);
	}
	if (status != B_OK)
		status = BMimeType(B_FILE_MIME_TYPE).GetIcon(&data, &size);

	BBitmap* icon = nullptr;
	if (status == B_OK) {
		icon = new BBitmap(BRect(0, 0, side - 1, side - 1), B_RGBA32);
		if (BIconUtils::GetVectorIcon(data, size, icon) != B_OK) {
			delete icon;
			icon = nullptr;
		}
	}
	delete[] data;
	fIcons[key] = icon;
	return icon;
}


// A document or music file: its type's icon, the name (or the song), and
// its size, or how much of it is here while it downloads.
void
MessageView::_DrawFile(const MessageRow& row, BRect box, rgb_color fg, float line)
{
	float d = box.Height();
	int32 side = (int32)d;
	BBitmap* icon = _TypeIcon(row.fileType, row.fileName, side);
	if (icon != nullptr) {
		SetDrawingMode(B_OP_ALPHA);
		DrawBitmapAsync(icon, box.LeftTop());
	}

	float left = box.left + d + roundf(line * 0.4f);
	float width = box.right - left;
	font_height bh;
	fBold.GetHeight(&bh);
	BString title(row.fileTitle);
	fBold.TruncateString(&title, B_TRUNCATE_MIDDLE, width);
	SetFont(&fBold);
	SetHighColor(fg);
	float top = box.top + roundf((d - 2 * line) / 2);
	DrawString(title.String(), BPoint(left, top + bh.ascent));

	BString detail;
	bool downloading = row.fileDone >= 0 && row.fileDone < row.fileSize;
	if (downloading) {
		detail << "Downloading" B_UTF8_ELLIPSIS " " << (int)(100 * row.fileDone / row.fileSize)
			<< "% of " << SizeText(row.fileSize);
	} else {
		detail = row.fileSize > 0 ? SizeText(row.fileSize) : BString("File");
		if (row.duration > 0) {
			detail << " \xC2\xB7 " << row.duration / 60 << ":"
				<< (row.duration % 60 < 10 ? "0" : "") << row.duration % 60;
		}
	}
	BFont small(&fPlain);
	small.SetSize(std::max(9.0f, floorf(fPlain.Size() * 0.85f)));
	font_height sh;
	small.GetHeight(&sh);
	small.TruncateString(&detail, B_TRUNCATE_END, width);
	SetFont(&small);
	SetHighColor(mix_color(fg, LowColor(), 160));
	float baseline = top + line + sh.ascent + 1;
	DrawString(detail.String(), BPoint(left, baseline));
	if (downloading) {
		// A thin bar under the text, filling as it comes.
		rgb_color accent = ui_color(B_CONTROL_HIGHLIGHT_COLOR);
		float y = std::min(box.bottom - 1, baseline + sh.descent + 2);
		SetHighColor(mix_color(accent, LowColor(), 110));
		FillRect(BRect(left, y, box.right, y + 1));
		SetHighColor(accent);
		FillRect(BRect(left, y, left + (box.right - left) * row.fileDone / row.fileSize, y + 1));
	}
	SetFont(&fPlain);
}


// Telegram's avatar colours, as in the chat list.
static const rgb_color kAvatarColors[] = {
	{0xe1, 0x70, 0x76, 255}, {0xfa, 0xa7, 0x74, 255}, {0xa6, 0x95, 0xe7, 255},
	{0x7b, 0xc8, 0x62, 255}, {0x6e, 0xc9, 0xcb, 255}, {0x65, 0xaa, 0xdd, 255},
	{0xee, 0x7a, 0xae, 255}
};


BBitmap*
MessageView::_AvatarBitmap(const MessageRow& row, BRect circle)
{
	// Round copies of the downloaded picture, or of its preview; cached
	// with the other images.
	std::string key = !row.avatarPath.IsEmpty()
		? "avatar:" + std::string(row.avatarPath.String())
		: "avatarmini:" + std::to_string(row.senderKey);
	if (row.avatarPath.IsEmpty() && row.avatarPreview.empty())
		return nullptr;
	bool found;
	BBitmap* cached = _Cached(key, &found);
	if (found)
		return cached;
	BBitmap* round = RoundAvatar(row.avatarPath.String(), row.avatarPreview,
		std::max<int32>(1, (int32)ceilf((circle.Width() + 1) * kOversample)));
	_Cache(key, round, false);  // nullptr too: don't decode again
	return round;
}


void
MessageView::_DrawAvatar(const MessageRow& row, BRect circle)
{
	SetDrawingMode(B_OP_ALPHA);
	if (BBitmap* bitmap = _AvatarBitmap(row, circle)) {
		DrawBitmapAsync(bitmap, bitmap->Bounds(), circle, B_FILTER_BITMAP_BILINEAR);
		return;
	}
	rgb_color color = kAvatarColors[(uint64)(row.senderKey < 0 ? -row.senderKey
		: row.senderKey) % 7];
	SetHighColor(color);
	FillEllipse(circle);
	BFont font((&fBold));
	font.SetSize(floorf(circle.Height() * 0.38f));
	SetFont(&font);
	font_height fh;
	font.GetHeight(&fh);
	SetHighColor(255, 255, 255);
	SetLowColor(color);
	float w = font.StringWidth(row.avatarInitials.String());
	DrawString(row.avatarInitials.String(), BPoint(circle.left + (circle.Width() - w) / 2,
		circle.top + (circle.Height() + fh.ascent - fh.descent) / 2));
	SetFont((&fPlain));
}


void
MessageView::AttachedToWindow()
{
	BView::AttachedToWindow();
	fLastHeight = Bounds().Height();
	_Relayout();
}


void
MessageView::SetEmptyText(const char* text)
{
	fEmptyText = text;
	Invalidate();
}


void
MessageView::SetMoreBelow(bool moreBelow)
{
	if (fMoreBelow != moreBelow) {
		fMoreBelow = moreBelow;
		Invalidate(_JumpButtonFrame());
	}
}


void
MessageView::SetTextScale(float scale)
{
	// The system fonts at the chosen size; everything drawn and measured
	// here uses these copies (Settings: Text size).
	fPlain = *be_plain_font;
	fBold = *be_bold_font;
	fFixed = *be_fixed_font;
	float size = roundf(be_plain_font->Size() * scale);
	fPlain.SetSize(size);
	fBold.SetSize(size);
	fFixed.SetSize(size);
	SetFont(&fPlain);
	fMeasured.clear();
	fPillWidths.clear();
	_ClearBitmaps();   // kept at the size they were drawn
	if (Window() != nullptr) {
		Anchor anchor = _SaveAnchor(Bounds().bottom);
		_Relayout();
		_RestoreAnchor(anchor);
		Invalidate();
	}
}


void
MessageView::SetHighlight(int64 id)
{
	if (fHighlight != id) {
		fHighlight = id;
		Invalidate();
	}
}


void
MessageView::SetVoiceProgress(int64 id, float progress)
{
	int64 old = fVoiceId;
	fVoiceId = id;
	fVoiceProgress = progress;
	for (size_t i = 0; i < fRows.size() && i < fLayout.size(); i++) {
		if (fRows[i].id != 0 && (fRows[i].id == id || fRows[i].id == old))
			Invalidate(fLayout[i].media);
	}
}


void
MessageView::SetUnreadCount(int32 count)
{
	if (fUnreadCount != count) {
		fUnreadCount = count;
		Invalidate(_JumpButtonFrame());
	}
}


void
MessageView::SetUnreadMentions(int32 count)
{
	if (count == fUnreadMentions)
		return;
	Invalidate(_MentionButtonFrame());
	fUnreadMentions = count;
	Invalidate(_MentionButtonFrame());
}


// Over the jump button when that shows, else in its place.
BRect
MessageView::_MentionButtonFrame() const
{
	BRect jump = _JumpButtonFrame();
	if (!fAtEnd || fMoreBelow)
		jump.OffsetBy(0, -jump.Height() - 6);
	return jump;
}


BRect
MessageView::_JumpButtonFrame() const
{
	// Bottom right of what's visible, in view coordinates; room for the badge.
	font_height fh;
	(&fPlain)->GetHeight(&fh);
	float size = roundf((fh.ascent + fh.descent) * 2.6f);
	BRect b = Bounds();
	return BRect(b.right - size - 14, b.bottom - size - 14 - size * 0.3f,
		b.right - 14, b.bottom - 14);
}


void
MessageView::SetMessages(const std::vector<MessageRow>& rows, bool scrollToEnd,
	int64 scrollTo)
{
	// New messages at the end keep a reader at the end; older ones loading
	// above, or an edit changing a message's height, keep what's on screen.
	Anchor anchor = _SaveAnchor(Bounds().bottom);
	if (scrollToEnd)
		anchor.atEnd = true;
	// No rows: another chat is opening, and message ids repeat between chats.
	if (rows.empty()) {
		fRevealed.clear();
		// The old chat's GIFs and stickers stop: each player holds its
		// file, its decoder and a frame (5-10 MB for a GIF).
		_ClearPlayers();
	}
	fRows = rows;
	// A sponsored message's view is reported once while it stays; opening
	// a chat empties the view first, so its next one counts again.
	std::set<int64> viewed;
	for (const MessageRow& row : fRows)
		if (row.sponsored && fSponsoredViewed.count(row.id))
			viewed.insert(row.id);
	fSponsoredViewed.swap(viewed);
	_Relayout();
	_RestoreAnchor(anchor);
	// The selection stays with its message while that's there (an edit
	// may have shortened it).
	if (fSelId != 0) {
		int32 i = _IndexOf(fSelId);
		if (i < 0)
			fSelId = 0;
		else {
			int32 chars = (int32)_MeasureRow(fRows[i]).widths.size();
			fSelAnchor = std::min(fSelAnchor, chars);
			fSelEnd = std::min(fSelEnd, chars);
		}
	}
	if (scrollTo != 0) {
		// The first unread message near the top, its "Unread messages"
		// separator above it.
		for (size_t i = 0; i < fRows.size(); i++) {
			if (fRows[i].id != scrollTo)
				continue;
			float top = (i > 0 ? fLayout[i - 1].bubble.top : fLayout[i].bubble.top) - 8;
			fRelayouting = true;
			ScrollTo(BPoint(0, std::max(0.0f, std::min(top,
				fContentHeight - Bounds().Height()))));
			fRelayouting = false;
			fAtEnd = fContentHeight - Bounds().bottom < 4;
			break;
		}
	}
	Invalidate();
}


const MessageView::Measured&
MessageView::_Measure(const BString& text, bool bold)
{
	BFont font(bold ? (&fBold) : (&fPlain));
	// Plain and bold can differ in size: both are part of the key.
	char prefix[32];
	snprintf(prefix, sizeof(prefix), "%c%.2f|", bold ? 'b' : 'p', font.Size());
	std::string key(prefix);
	key.append(text.String(), text.Length());
	auto it = fMeasured.find(key);
	if (it != fMeasured.end())
		return it->second;

	Measured m;
	int32 chars = text.CountChars();
	m.offsets.reserve(chars + 1);
	const char* bytes = text.String();
	for (int32 i = 0; i < text.Length();) {
		m.offsets.push_back(i);
		unsigned char c = bytes[i];
		i += c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : 4;
	}
	m.offsets.push_back(text.Length());
	chars = (int32)m.offsets.size() - 1;
	m.widths.resize(chars);
	if (chars > 0) {
		font.GetEscapements(bytes, chars, m.widths.data());
		for (float& w : m.widths) {
			w *= font.Size();
			m.total += w;
		}
	}
	return fMeasured.emplace(key, std::move(m)).first->second;
}


void
MessageView::_FontFor(uint32 style, BFont* font) const
{
	// Always from (&fPlain): the view's current font is whatever the
	// last run drew with (a bold base made links bold and too wide).
	BFont plain((&fPlain));
	if (style & pp::kCode) {
		*font = *(&fFixed);
		font->SetSize(plain.Size());
		return;
	}
	*font = (style & pp::kBold) ? *(&fBold) : plain;
	font->SetSize(plain.Size());
	if (style & pp::kItalic) {
		// B_REGULAR_FACE can't be combined with italic: build the face.
		uint16 face = B_ITALIC_FACE;
		if (style & pp::kBold)
			face |= B_BOLD_FACE;
		font->SetFace(face);
	}
}


// Only these styles change a character's width.
static uint32
FontStyle(uint32 style)
{
	return style & (pp::kBold | pp::kItalic | pp::kCode);
}


const MessageView::Measured&
MessageView::_MeasureRow(const MessageRow& row)
{
	if (row.spans.empty())
		return _Measure(row.text, false);
	BFont plain((&fPlain));
	char prefix[32];
	snprintf(prefix, sizeof(prefix), "s%.2f|", plain.Size());
	std::string key = prefix + pp::EncodeSpans(row.spans) + "|";
	key.append(row.text.String(), row.text.Length());
	auto it = fMeasured.find(key);
	if (it != fMeasured.end())
		return it->second;

	Measured m;
	const char* bytes = row.text.String();
	for (int32 i = 0; i < row.text.Length();) {
		m.offsets.push_back(i);
		unsigned char c = bytes[i];
		i += c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : 4;
	}
	m.offsets.push_back(row.text.Length());
	int32 chars = (int32)m.offsets.size() - 1;
	m.widths.resize(chars);
	std::vector<uint32> styles(chars, 0);
	for (const pp::Span& span : row.spans)
		for (int32 c = 0; c < chars; c++)
			if (m.offsets[c] >= span.start && m.offsets[c] < span.start + span.length)
				styles[c] |= span.style;
	// One GetEscapements call per run of characters in the same font.
	for (int32 c = 0; c < chars;) {
		int32 end = c + 1;
		while (end < chars && FontStyle(styles[end]) == FontStyle(styles[c]))
			end++;
		BFont font;
		_FontFor(styles[c], &font);
		font.GetEscapements(bytes + m.offsets[c], end - c, m.widths.data() + c);
		for (int32 k = c; k < end; k++) {
			m.widths[k] *= font.Size();
			m.total += m.widths[k];
		}
		c = end;
	}
	return fMeasured.emplace(key, std::move(m)).first->second;
}


std::vector<BString>
MessageView::_Wrap(const BString& text, const Measured& m, float width, float* widest,
	std::vector<int32>* lineChars)
{
	// Greedy wrap at spaces over the measured widths; a word longer than a
	// line is cut between characters. No app_server calls.
	const char* bytes = text.String();
	std::vector<BString> lines;
	*widest = 0;

	int32 count = (int32)m.widths.size();
	int32 lineStart = 0;      // character index
	int32 lastBreak = -1;     // index after the last space on this line
	float lineWidth = 0;
	float widthAtBreak = 0;
	auto emit = [&](int32 from, int32 to, float w) {
		// Drop the newline itself; keep trailing spaces out of the width.
		int32 a = m.offsets[from], b = m.offsets[to];
		BString line;
		line.SetTo(bytes + a, b - a);
		lines.push_back(line);
		if (lineChars != nullptr)
			lineChars->push_back(from);
		*widest = std::max(*widest, w);
	};

	for (int32 i = 0; i < count; i++) {
		char c = bytes[m.offsets[i]];
		if (c == '\n') {
			emit(lineStart, i, lineWidth);
			lineStart = i + 1;
			lastBreak = -1;
			lineWidth = 0;
			continue;
		}
		float w = m.widths[i];
		if (lineWidth + w > width && i > lineStart) {
			if (lastBreak > lineStart) {
				emit(lineStart, lastBreak, widthAtBreak);
				lineWidth -= widthAtBreak;
				lineStart = lastBreak;
			} else {
				emit(lineStart, i, lineWidth);
				lineStart = i;
				lineWidth = 0;
			}
			lastBreak = -1;
		}
		lineWidth += w;
		if (c == ' ') {
			lastBreak = i + 1;
			widthAtBreak = lineWidth;
		}
	}
	emit(lineStart, count, lineWidth);
	return lines;
}


void
MessageView::_Relayout()
{
	// The measuring cache is emptied here only, before any row's
	// measurements are held: emptying it inside _Measure freed the ones a
	// caller still read (links and spoilers, after _Width).
	// 3000 is a few screens of messages in several chats; 20000 (every
	// message's whole text as a key, and its widths) took 20 MB.
	if (fMeasured.size() > 3000)
		fMeasured.clear();
	if (fPillWidths.size() > 2000)
		fPillWidths.clear();
	// Stickers move: where they were drawn is learnt again.
	for (auto& [key, playing] : fPlaying)
		playing.spots.clear();
	BFont font;
	GetFont(&font);
	font_height fh;
	font.GetHeight(&fh);
	float line = ceilf(fh.ascent + fh.descent + fh.leading);
	float pad = roundf(line * 0.5f);
	float width = Bounds().Width();
	// Paper Plane's bubbles stop at about two thirds of a wide window.
	float maxBubble = std::max(line * 6, std::min(width * 0.75f, line * 32));

	// Groups leave a column for the senders' pictures.
	float avatar = roundf(line * 2.4f);
	bool avatars = false;
	for (const MessageRow& row : fRows)
		avatars |= row.showAvatar;
	float avatarColumn = avatars ? avatar + pad * 0.6f : 0;

	fLayout.clear();
	float y = pad;
	for (const MessageRow& row : fRows) {
		Layout l;
		float textWidth = maxBubble - 2 * pad;
		float widest = 0;
		const Measured& measured = _MeasureRow(row);
		l.lines = _Wrap(row.text, measured, textWidth, &widest, &l.lineChars);
		float meta = _Width(row.time) + (row.edited ? _Width("edited ") : 0) + line * 2;
		float nameWidth = row.sender.IsEmpty() ? 0 : _Width(row.sender, true);
		float bubbleWidth = std::min(maxBubble,
			std::max({widest, nameWidth, meta}) + 2 * pad);
		const BString& forwardLabel = row.forward;
		float forwardWidth = forwardLabel.IsEmpty() ? 0 : _Width(forwardLabel);
		bool hasReply = !row.replyText.IsEmpty() || !row.replySender.IsEmpty();
		float replyWidth = hasReply ? std::max(_Width(row.replySender, true),
			std::min(_Width(row.replyText), textWidth)) + pad : 0;
		bubbleWidth = std::min(maxBubble, std::max({bubbleWidth,
			forwardWidth + 2 * pad, replyWidth + 2 * pad}));

		// A photo fills the bubble's width (up to a height limit); a
		// sticker is a fixed box with no bubble, like Paper Plane's.
		float mediaW = 0, mediaH = 0;
		// Stickers and round video messages go without a bubble.
		bool sticker = row.mediaKind == 2 || row.mediaKind == 5;
		if (row.mediaKind == 7) {
			mediaW = mediaH = roundf(line * 5);
			bubbleWidth = std::max(bubbleWidth, std::min(maxBubble, mediaW + 2 * pad));
		} else if (row.mediaKind == 8) {
			// The name decides the width, within reason.
			mediaH = roundf(line * 2.4f);
			mediaW = std::min(maxBubble - 2 * pad, std::max(line * 10,
				mediaH + roundf(line * 0.4f) + _Width(row.fileTitle, true) + 2));
			bubbleWidth = std::max(bubbleWidth, std::min(maxBubble, mediaW + 2 * pad));
		} else if (row.mediaKind == 6) {
			mediaW = std::min(maxBubble - 2 * pad, line * 14);
			mediaH = roundf(line * 2.4f);
			bubbleWidth = std::max(bubbleWidth, std::min(maxBubble, mediaW + 2 * pad));
		} else if (row.mediaKind != 0) {
			float w = row.mediaWidth > 0 ? row.mediaWidth : 4;
			float h = row.mediaHeight > 0 ? row.mediaHeight : 3;
			float boxW = row.mediaKind == 5 ? line * 13 : sticker ? line * 9 : maxBubble - pad;
			float boxH = row.mediaKind == 5 ? line * 13 : sticker ? line * 9 : line * 20;
			if (sticker && row.imagePath.IsEmpty() && row.minithumbnail.empty()
				&& row.animationPath.IsEmpty() && !row.emoji.IsEmpty())
				boxW = boxH = line * 4;  // just the emoji
			float scale = std::min(boxW / w, boxH / h);
			if (!sticker)
				scale = std::min(scale, 2.0f);  // don't blow small photos up much
			mediaW = std::max(line * 4, roundf(w * scale));
			mediaH = std::max(line * 3, roundf(h * scale));
			bubbleWidth = sticker ? std::max(mediaW, bubbleWidth)
				: std::max(bubbleWidth, std::min(maxBubble, mediaW + pad));
		}

		float y0 = y + pad;
		if (!row.sender.IsEmpty())
			y0 += line;
		l.forwardTop = y0;
		if (!forwardLabel.IsEmpty())
			y0 += line;
		l.replyTop = y0;
		if (hasReply)
			y0 += line * 2 + pad * 0.5f;
		if (row.mediaKind != 0) {
			if (sticker && row.sender.IsEmpty() && forwardLabel.IsEmpty() && !hasReply)
				y0 = y;  // no bubble around a bare sticker
			l.media.Set(0, y0, mediaW - 1, y0 + mediaH - 1);
			y0 += mediaH + pad * 0.5f;
		}
		l.textTop = y0;
		// Reaction pills: one row below the text (wrapping if needed).
		BFont pillFont((&fPlain));
		pillFont.SetSize(std::max(11.0f, floorf((&fPlain)->Size())));
		float pillH = roundf(line * 1.25f);
		std::vector<float> pillW;
		for (const MessageRow::Reaction& r : row.reactions) {
			BString label(r.emoji);
			label << " " << r.count;
			auto known = fPillWidths.find(label.String());
			if (known == fPillWidths.end())
				known = fPillWidths.emplace(label.String(), pillFont.StringWidth(label.String())).first;
			pillW.push_back(known->second + pillH);
		}
		if (l.lines.size() == 1 && l.lines[0].IsEmpty()) {
			l.lines.clear();  // no caption
			l.lineChars.clear();
		}
		// A sponsored message's button, the bubble's width, below the text.
		float buttonH = 0;
		if (row.sponsored && !row.buttonText.IsEmpty()) {
			buttonH = roundf(line * 1.6f);
			bubbleWidth = std::max(bubbleWidth, std::min(maxBubble,
				_Width(row.buttonText, true) + line * 2 + 2 * pad));
		}
		float pillRows = 0;
		if (!pillW.empty()) {
			float rowX = 0, maxRow = std::max(bubbleWidth - 2 * pad, maxBubble - 2 * pad);
			pillRows = 1;
			for (float w : pillW) {
				if (rowX > 0 && rowX + w > maxRow) {
					pillRows++;
					rowX = 0;
				}
				rowX += w + 4;
			}
			bubbleWidth = std::max(bubbleWidth, std::min(maxBubble,
				(pillRows == 1 ? rowX : maxRow) + 2 * pad));
		}
		float pillsTop = y0 + line * l.lines.size() + (pillRows > 0 ? pad * 0.4f : 0);
		float height = (y0 - y) + line * l.lines.size()
			+ pillRows * (pillH + 4) + (pillRows > 0 ? pad * 0.4f : 0) + line + pad * 0.5f;
		float buttonTop = pillsTop + pillRows * (pillH + 4) + pad * 0.5f;
		if (buttonH > 0)
			height += buttonH + pad * 0.5f;
		if (row.service) {
			bubbleWidth = std::min(width - 2 * pad, widest + 2 * pad);
			height = line * l.lines.size() + pad;
		}

		float left = row.service ? (width - bubbleWidth) / 2
			: row.outgoing ? width - pad * 2 - bubbleWidth : pad * 2 + avatarColumn;
		l.bubble.Set(left, y, left + bubbleWidth, y + height);
		if (hasReply && row.replyTo != 0 && !row.service)
			l.reply.Set(left, l.replyTop, left + bubbleWidth, l.replyTop + line * 2 - 1);
		if (row.sponsored && !row.sender.IsEmpty())
			l.title.Set(left + pad, y + pad, left + pad + nameWidth, y + pad + line - 1);
		if (buttonH > 0)
			l.button.Set(left + pad, buttonTop, left + bubbleWidth - pad, buttonTop + buttonH - 1);
		if (row.service)
			l.textTop = y + pad * 0.5f;
		if (row.mediaKind != 0)
			l.media.OffsetBy(sticker ? left : row.mediaKind >= 6 ? left + pad
				: left + (bubbleWidth - mediaW) / 2, 0);

		// Where the reaction pills go.
		{
			float px = left + pad, py = pillsTop, maxRight = left + bubbleWidth - pad;
			for (float w : pillW) {
				if (px > left + pad && px + w > maxRight) {
					px = left + pad;
					py += pillH + 4;
				}
				l.reactions.push_back(BRect(px, py, px + w - 1, py + pillH - 1));
				px += w + 4;
			}
		}

		// Where the links and spoilers are, for clicks.
		for (const pp::Span& span : row.spans) {
			if ((span.style & (pp::kLink | pp::kSpoiler)) == 0)
				continue;
			for (size_t li = 0; li < l.lineChars.size(); li++) {
				int32 c0 = l.lineChars[li];
				int32 c1 = li + 1 < l.lineChars.size() ? l.lineChars[li + 1]
					: (int32)measured.widths.size();
				float x = left + pad, x0 = -1, x1 = -1;
				for (int32 c = c0; c < c1; c++) {
					int32 b = measured.offsets[c];
					if (b >= span.start && b < span.start + span.length) {
						if (x0 < 0)
							x0 = x;
						x1 = x + measured.widths[c];
					}
					x += measured.widths[c];
				}
				if (x0 >= 0) {
					float top = l.textTop + line * li;
					BRect frame(x0, top, x1, top + line - 1);
					if (span.style & pp::kLink)
						l.links.push_back({frame, span.url});
					if (span.style & pp::kSpoiler)
						l.spoilers.push_back(frame);
				}
			}
		}
		fLayout.push_back(l);
		y += height + pad;
	}
	fContentHeight = y;
	bool relayouting = fRelayouting;
	fRelayouting = true;
	_UpdateScrollBar();
	fRelayouting = relayouting;
}


MessageView::Anchor
MessageView::_SaveAnchor(float viewBottom) const
{
	Anchor anchor;
	anchor.atEnd = fAtEnd || fLayout.empty();
	if (anchor.atEnd)
		return anchor;
	// The last real message (not a date) that reaches into the view.
	for (size_t i = fLayout.size(); i-- > 0;) {
		if (fRows[i].id == 0 || fLayout[i].bubble.top >= viewBottom)
			continue;
		anchor.id = fRows[i].id;
		anchor.fromBottom = viewBottom - fLayout[i].bubble.bottom;
		return anchor;
	}
	anchor.atEnd = true;
	return anchor;
}


void
MessageView::_RestoreAnchor(const Anchor& anchor)
{
	float height = Bounds().Height();
	float maxTop = std::max(0.0f, fContentHeight - height);
	// At the end, or where the reader was if the anchor message went
	// (deleted, or its sender ignored): not a jump to the newest.
	float top = anchor.atEnd ? maxTop : Bounds().top;
	if (!anchor.atEnd) {
		for (size_t i = 0; i < fRows.size(); i++) {
			if (fRows[i].id == anchor.id) {
				top = fLayout[i].bubble.bottom + anchor.fromBottom - height;
				break;
			}
		}
	}
	top = std::min(std::max(0.0f, roundf(top)), maxTop);
	fRelayouting = true;
	ScrollTo(BPoint(0, top));
	fRelayouting = false;
	fAtEnd = anchor.atEnd || fContentHeight - Bounds().bottom < 4;
	fLastHeight = height;
}


void
MessageView::_UpdateScrollBar()
{
	BScrollBar* bar = ScrollBar(B_VERTICAL);
	if (bar == nullptr)
		return;
	float visible = Bounds().Height();
	float range = std::max(0.0f, fContentHeight - visible);
	bar->SetRange(0, range);
	bar->SetProportion(fContentHeight > 0 ? std::min(1.0f, visible / fContentHeight) : 1);
	font_height fh;
	GetFontHeight(&fh);
	bar->SetSteps(ceilf(fh.ascent + fh.descent) * 3, std::max(visible - 20, 20.0f));
}


void
MessageView::ScrollTo(BPoint where)
{
	// The jump button stays at the bottom right of what's visible: redraw
	// where it was and where it goes (scrolling moves its pixels too).
	BRect oldButton = _JumpButtonFrame() | _MentionButtonFrame();
	BView::ScrollTo(where);
	Invalidate(oldButton);
	Invalidate(_JumpButtonFrame() | _MentionButtonFrame());
	// The scroll bar calls this while we re-layout (SetRange clamps its
	// value): that's not the reader moving.
	if (fRelayouting)
		return;
	bool wasAtEnd = fAtEnd;
	fAtEnd = fContentHeight - Bounds().bottom < 4;
	if (wasAtEnd != fAtEnd && fUnreadMentions > 0) {
		// The "@" button moves up or down with the jump button.
		BRect jump = _JumpButtonFrame();
		Invalidate(jump | jump.OffsetByCopy(0, -jump.Height() - 6));
	}
	if (fAtEnd && fMoreBelow && Window() != nullptr)
		Window()->PostMessage(kMsgLoadNewer);
	// At the top of a history taller than the view: ask for older messages.
	if (Window() != nullptr && where.y <= 0 && !fRows.empty()
		&& fContentHeight > Bounds().Height())
		Window()->PostMessage(kMsgLoadOlder);
}


int64
MessageView::BottomMessage(float* fromBottom, bool* atEnd) const
{
	*atEnd = fAtEnd;
	bool saved = fAtEnd;
	const_cast<MessageView*>(this)->fAtEnd = false;
	Anchor anchor = _SaveAnchor(Bounds().bottom);
	const_cast<MessageView*>(this)->fAtEnd = saved;
	*fromBottom = anchor.fromBottom;
	return anchor.id;
}


void
MessageView::ScrollToMessage(int64 id)
{
	for (size_t i = 0; i < fRows.size(); i++) {
		if (fRows[i].id == id) {
			ScrollTo(BPoint(0, std::max(0.0f, std::min(fLayout[i].bubble.top - 8,
				fContentHeight - Bounds().Height()))));
			return;
		}
	}
}


BRect
MessageView::Frame(int64 id) const
{
	int32 i = _IndexOf(id);
	return i >= 0 && id != 0 ? fLayout[i].bubble : BRect();
}


const MessageRow*
MessageView::Row(int64 id) const
{
	for (const MessageRow& row : fRows)
		if (row.id == id && id != 0)
			return &row;
	return nullptr;
}


void
MessageView::MouseDown(BPoint where)
{
	MakeFocus(false);
	uint32 buttons = 0;
	if (BMessage* current = Window()->CurrentMessage())
		current->FindInt32("buttons", (int32*)&buttons);
	if ((buttons & B_PRIMARY_MOUSE_BUTTON) != 0) {
		if ((!fAtEnd || fMoreBelow) && _JumpButtonFrame().Contains(where)) {
			Window()->PostMessage(kMsgJumpToLatest);
			return;
		}
		if (fUnreadMentions > 0 && _MentionButtonFrame().Contains(where)) {
			Window()->PostMessage(kMsgJumpToMention);
			return;
		}
		for (size_t i = 0; i < fLayout.size(); i++) {
			if (!fLayout[i].bubble.Contains(where))
				continue;
			if (fLayout[i].reply.Contains(where)) {
				BMessage show(kMsgShowReply);
				show.AddInt64("message_id", fRows[i].replyTo);
				Window()->PostMessage(&show);
				return;
			}
			// A sponsored message's button and title open its link.
			if (fRows[i].sponsored && (fLayout[i].button.Contains(where)
					|| fLayout[i].title.Contains(where))) {
				_SponsoredClick(fRows[i].id, "", false);
				return;
			}
			for (size_t k = 0; k < fLayout[i].reactions.size()
					&& k < fRows[i].reactions.size(); k++) {
				if (fLayout[i].reactions[k].Contains(where)) {
					// Our reaction comes off; anyone else's is added for us.
					BMessage react(kMsgReact);
					react.AddInt64("message_id", fRows[i].id);
					react.AddString("emoji", fRows[i].reactions[k].emoji);
					react.AddBool("add", !fRows[i].reactions[k].chosen);
					Window()->PostMessage(&react);
					return;
				}
			}
			// A link opens when the button comes up, unless the press
			// became a selection.
			fPendingLink.clear();
			for (const Layout::Link& link : fLayout[i].links)
				if (link.frame.Contains(where))
					fPendingLink = link.url;
			fPendingSponsored = fRows[i].sponsored ? fRows[i].id : 0;
			// A spoiler in the text: clicking it shows it.
			bool spoiler = false;
			for (const BRect& frame : fLayout[i].spoilers)
				spoiler |= frame.Contains(where);
			if (spoiler && !fRevealed.count(fRows[i].id)) {
				fRevealed.insert(fRows[i].id);
				Invalidate(fLayout[i].bubble);
				fPendingLink.clear();
				return;
			}
			// Selecting text: drag for a stretch, double-click for a word,
			// triple-click for the whole message.
			if (_TextFrame(i).Contains(where)) {
				int32 clicks = 1;
				Window()->CurrentMessage()->FindInt32("clicks", &clicks);
				const Measured& m = _MeasureRow(fRows[i]);
				int32 chars = (int32)m.widths.size();
				int32 at = _CharAt(i, where);
				fPressPoint = where;
				// A press in the selection may drag it out.
				if (clicks == 1 && fSelId == fRows[i].id
					&& at >= std::min(fSelAnchor, fSelEnd)
					&& at < std::max(fSelAnchor, fSelEnd)) {
					fPendingTextDrag = true;
					fPendingLink.clear();
					SetMouseEventMask(B_POINTER_EVENTS, B_NO_POINTER_HISTORY);
					return;
				}
				if (clicks >= 3 && fPendingLink.empty())
					_SetSelection(fRows[i].id, 0, chars);
				else if (clicks == 2 && fPendingLink.empty()) {
					const char* bytes = fRows[i].text.String();
					auto word = [&](int32 c) {
						unsigned char b = bytes[m.offsets[c]];
						return b >= 0x80 || isalnum(b) || b == '_' || b == '\'';
					};
					int32 from = std::min(at, chars - 1), to = from;
					if (from >= 0 && word(from)) {
						while (from > 0 && word(from - 1))
							from--;
						while (to < chars && word(to))
							to++;
					} else
						to = from + 1;
					_SetSelection(fRows[i].id, std::max(0, from), std::min(chars, to));
				} else {
					_SetSelection(fRows[i].id, at, at);
					fSelecting = true;
					if (fCursor != 1) {
						fCursor = 1;  // selecting, even from a link
						BCursor beam(B_CURSOR_ID_I_BEAM);
						SetViewCursor(&beam);
					}
					SetMouseEventMask(B_POINTER_EVENTS, B_NO_POINTER_HISTORY);
				}
				MakeFocus(true);  // for Cmd+C
				return;
			}
		}
		_SetSelection(0, 0, 0);
		for (size_t i = 0; i < fRows.size(); i++) {
			const MessageRow& row = fRows[i];
			if (row.mediaKind == 0 || row.mediaKind == 2
				|| !fLayout[i].media.Contains(where))
				continue;
			if (row.spoiler && !row.secret && !fRevealed.count(row.id)) {
				fRevealed.insert(row.id);  // show it in place
				Invalidate(fLayout[i].media);
				return;
			}
			// Opened on release, unless it's dragged out first.
			fPendingMedia = row.id;
			fPressPoint = where;
			SetMouseEventMask(B_POINTER_EVENTS, B_NO_POINTER_HISTORY);
			return;
		}
		return;
	}
	if ((buttons & B_SECONDARY_MOUSE_BUTTON) == 0)
		return;
	for (size_t i = 0; i < fRows.size(); i++) {
		if (fRows[i].id == 0 || fRows[i].service || !fLayout[i].bubble.Contains(where))
			continue;
		// A sponsored message isn't one of the chat's: the window's own menu.
		BMessage menu(kMsgMessageMenu);
		menu.AddBool("sponsored", fRows[i].sponsored);
		menu.AddInt64("message_id", fRows[i].id);
		menu.AddPoint("where", ConvertToScreen(where));
		Window()->PostMessage(&menu);
		return;
	}
}


void
MessageView::_DrawText(const MessageRow& row, const Layout& l, float x, float line,
	rgb_color fg, rgb_color fill)
{
	// Each line drawn in runs of the same style: fonts, link colour,
	// underline and strike-through, code on a tint, spoilers as a bar.
	const Measured& m = _MeasureRow(row);
	int32 chars = (int32)m.widths.size();
	std::vector<uint32> styles(chars, 0);
	for (const pp::Span& span : row.spans)
		for (int32 c = 0; c < chars; c++)
			if (m.offsets[c] >= span.start && m.offsets[c] < span.start + span.length)
				styles[c] |= span.style;
	// The selection splits runs too, so it gets its own background.
	const uint32 kSelected = 0x40000000;
	if (row.id == fSelId && fSelAnchor != fSelEnd) {
		int32 from = std::max(0, std::min(fSelAnchor, fSelEnd));
		int32 to = std::min(chars, std::max(fSelAnchor, fSelEnd));
		for (int32 c = from; c < to; c++)
			styles[c] |= kSelected;
	}
	bool revealed = fRevealed.count(row.id) > 0;
	rgb_color accent = ui_color(B_CONTROL_HIGHLIGHT_COLOR);
	rgb_color selection = mix_color(fill, accent, 96);
	font_height fh;
	GetFontHeight(&fh);
	const char* bytes = row.text.String();

	for (size_t li = 0; li < l.lineChars.size(); li++) {
		int32 c0 = l.lineChars[li];
		int32 c1 = li + 1 < l.lineChars.size() ? l.lineChars[li + 1] : chars;
		float baseline = l.textTop + line * li + fh.ascent;
		float cx = x;
		for (int32 c = c0; c < c1;) {
			int32 end = c + 1;
			while (end < c1 && styles[end] == styles[c])
				end++;
			// A line's own newline isn't drawn.
			int32 drawEnd = end;
			while (drawEnd > c && bytes[m.offsets[drawEnd - 1]] == '\n')
				drawEnd--;
			float w = 0;
			for (int32 k = c; k < end; k++)
				w += m.widths[k];
			uint32 st = styles[c];
			BFont font;
			_FontFor(st, &font);
			SetFont(&font);
			BRect box(cx, baseline - fh.ascent, cx + w - 1, baseline + fh.descent);
			rgb_color background = fill;
			if (st & kSelected) {
				background = selection;
				SetHighColor(selection);
				FillRect(BRect(box.left, l.textTop + line * li, box.right,
					l.textTop + line * (li + 1) - 1));
			} else if (st & pp::kCode) {
				SetHighColor(mix_color(fill, fg, 25));
				FillRect(box);
			}
			if ((st & pp::kSpoiler) && !revealed) {
				SetHighColor(mix_color(fill, fg, 140));
				FillRoundRect(box, 3, 3);
			} else {
				rgb_color color = (st & pp::kLink) ? ReadableColor(accent, background, fg)
					: (st & pp::kQuote) ? mix_color(fg, fill, 60) : fg;
				SetHighColor(color);
				SetLowColor(background);
				if (drawEnd > c)
					DrawString(bytes + m.offsets[c], m.offsets[drawEnd] - m.offsets[c],
						BPoint(cx, baseline));
				if (st & (pp::kUnderline | pp::kLink))
					StrokeLine(BPoint(cx, baseline + 1), BPoint(cx + w - 1, baseline + 1));
				if (st & pp::kStrike) {
					float mid = baseline - fh.ascent * 0.32f;
					StrokeLine(BPoint(cx, mid), BPoint(cx + w - 1, mid));
				}
			}
			cx += w;
			c = end;
		}
	}
	SetFont((&fPlain));
}


void
MessageView::MouseUp(BPoint where)
{
	bool dragged = fSelecting && fSelAnchor != fSelEnd
		&& (std::fabs(where.x - fPressPoint.x) > 3 || std::fabs(where.y - fPressPoint.y) > 3);
	if ((fSelecting && !dragged) || fPendingTextDrag)
		_SetSelection(0, 0, 0);  // a plain click
	fPendingTextDrag = false;
	fSelecting = false;
	if (!fPendingLink.empty() && !dragged) {
		if (fPendingSponsored != 0)
			_SponsoredClick(fPendingSponsored, fPendingLink, false);
		else {
			BMessage open(kMsgOpenUrl);
			open.AddString("url", fPendingLink.c_str());
			Window()->PostMessage(&open);
		}
	}
	fPendingLink.clear();
	if (fPendingMedia != 0) {
		// A sponsored message's media opens its link (and counts the click)
		int32 i = _IndexOf(fPendingMedia);
		if (i >= 0 && fRows[i].sponsored)
			_SponsoredClick(fPendingMedia, "", true);
		else {
			BMessage open(kMsgOpenMedia);
			open.AddInt64("message_id", fPendingMedia);
			Window()->PostMessage(&open);
		}
		fPendingMedia = 0;
	}
	fPendingSponsored = 0;
	BView::MouseUp(where);
}


void
MessageView::_SponsoredClick(int64 id, const std::string& url, bool media)
{
	// Telegram counts the click before its link opens.
	BMessage click(kMsgSponsoredClick);
	click.AddInt64("message_id", id);
	click.AddString("url", url.c_str());
	click.AddBool("media", media);
	Window()->PostMessage(&click);
}


void
MessageView::KeyDown(const char* bytes, int32 count)
{
	// The view only has the focus to copy a selection: typing goes back
	// to the entry (the window's filter takes Escape).
	if (bytes[0] == B_PAGE_UP || bytes[0] == B_PAGE_DOWN) {
		ScrollPage(bytes[0] == B_PAGE_DOWN ? 1 : -1);
		return;
	}
	if ((unsigned char)bytes[0] >= ' ' && bytes[0] != B_DELETE) {
		if (BView* entry = Window()->FindView("entry")) {
			entry->MakeFocus(true);
			Window()->PostMessage(Window()->CurrentMessage(), entry);
			return;
		}
	}
	BView::KeyDown(bytes, count);
}


void
MessageView::ScrollPage(int32 direction)
{
	BScrollBar* bar = ScrollBar(B_VERTICAL);
	if (bar == nullptr)
		return;
	float small, big;
	bar->GetSteps(&small, &big);
	bar->SetValue(bar->Value() + direction * big);
}


BString
MessageView::SelectedText(int64 id)
{
	int32 i = _IndexOf(fSelId);
	if (i < 0 || fSelAnchor == fSelEnd || (id != 0 && id != fSelId))
		return BString();
	const Measured& m = _MeasureRow(fRows[i]);
	int32 chars = (int32)m.widths.size();
	int32 from = std::max(0, std::min(fSelAnchor, fSelEnd));
	int32 to = std::min(chars, std::max(fSelAnchor, fSelEnd));
	BString text;
	text.SetTo(fRows[i].text.String() + m.offsets[from], m.offsets[to] - m.offsets[from]);
	return text;
}


int32
MessageView::_IndexOf(int64 id) const
{
	if (id == 0)
		return -1;
	for (size_t i = 0; i < fRows.size() && i < fLayout.size(); i++)
		if (fRows[i].id == id)
			return (int32)i;
	return -1;
}


float
MessageView::_LineHeight() const
{
	font_height fh;
	fPlain.GetHeight(&fh);
	return ceilf(fh.ascent + fh.descent + fh.leading);
}


// Where a message's text is (not service lines, not hidden spoilers).
BRect
MessageView::_TextFrame(size_t index) const
{
	const MessageRow& row = fRows[index];
	const Layout& l = fLayout[index];
	if (row.service || row.id == 0 || l.lines.empty())
		return BRect();
	float line = _LineHeight();
	float pad = roundf(line * 0.5f);
	return BRect(l.bubble.left + pad, l.textTop, l.bubble.right - pad,
		l.textTop + line * l.lines.size() - 1);
}


// The character boundary nearest `where` in message `index`'s text:
// above the text is its start, below it its end.
int32
MessageView::_CharAt(size_t index, BPoint where)
{
	const Layout& l = fLayout[index];
	const Measured& m = _MeasureRow(fRows[index]);
	int32 chars = (int32)m.widths.size();
	if (l.lineChars.empty())
		return 0;
	float line = _LineHeight();
	float pad = roundf(line * 0.5f);
	if (where.y < l.textTop)
		return 0;
	size_t li = (size_t)((where.y - l.textTop) / line);
	if (li >= l.lineChars.size())
		return chars;
	int32 c0 = l.lineChars[li];
	int32 c1 = li + 1 < l.lineChars.size() ? l.lineChars[li + 1] : chars;
	const char* bytes = fRows[index].text.String();
	float x = l.bubble.left + pad;
	for (int32 c = c0; c < c1; c++) {
		if (bytes[m.offsets[c]] == '\n' || where.x < x + m.widths[c] / 2)
			return c;
		x += m.widths[c];
	}
	return c1;
}


void
MessageView::_SetSelection(int64 id, int32 anchor, int32 end)
{
	if (id == fSelId && anchor == fSelAnchor && end == fSelEnd)
		return;
	int32 old = _IndexOf(fSelId);
	fSelId = id;
	fSelAnchor = anchor;
	fSelEnd = end;
	if (old >= 0)
		Invalidate(fLayout[old].bubble);
	int32 now = _IndexOf(id);
	if (now >= 0 && now != old)
		Invalidate(fLayout[now].bubble);
}


void
MessageView::FrameResized(float width, float height)
{
	// The layout still has the old width; the anchor is taken from where
	// the old bottom edge was (the top doesn't move when a view resizes).
	float oldBottom = Bounds().top + fLastHeight;
	Anchor anchor = _SaveAnchor(oldBottom);
	BView::FrameResized(width, height);
	_Relayout();
	_RestoreAnchor(anchor);
}


void
MessageView::Draw(BRect updateRect)
{
	rgb_color bg = ui_color(B_LIST_BACKGROUND_COLOR);
	rgb_color fg = ui_color(B_LIST_ITEM_TEXT_COLOR);
	rgb_color dim = mix_color(fg, bg, 110);
	rgb_color incoming = mix_color(bg, fg, 22);
	rgb_color outgoing = mix_color(bg, ui_color(B_CONTROL_HIGHLIGHT_COLOR), 70);

	SetLowColor(bg);
	FillRect(updateRect, B_SOLID_LOW);

	if (fRows.empty()) {
		SetHighColor(dim);
		BRect b = Bounds();
		float w = StringWidth(fEmptyText.String());
		DrawString(fEmptyText.String(), BPoint(b.left + (b.Width() - w) / 2,
			b.top + b.Height() / 2));
		return;
	}

	font_height fh;
	GetFontHeight(&fh);
	float line = ceilf(fh.ascent + fh.descent + fh.leading);
	float pad = roundf(line * 0.5f);

	SetDrawingMode(B_OP_ALPHA);
	for (size_t i = 0; i < fRows.size(); i++) {
		const MessageRow& row = fRows[i];
		const Layout& l = fLayout[i];
		if (!l.bubble.Intersects(updateRect))
			continue;

		bool bareSticker = (row.mediaKind == 2 || row.mediaKind == 5) && row.sender.IsEmpty()
			&& row.forward.IsEmpty() && row.replyText.IsEmpty()
			&& row.replySender.IsEmpty() && row.text.IsEmpty();
		rgb_color fill = row.service || bareSticker ? bg
			: row.outgoing ? outgoing : incoming;
		SetHighColor(fill);
		if (!bareSticker)
			FillRoundRect(l.bubble, pad * 1.4f, pad * 1.4f);
		if (row.id != 0 && row.id == fHighlight) {
			SetHighColor(ui_color(B_CONTROL_HIGHLIGHT_COLOR));
			SetPenSize(2);
			StrokeRoundRect(l.bubble.InsetByCopy(1, 1), pad * 1.4f, pad * 1.4f);
			SetPenSize(1);
		}
		SetLowColor(fill);

		if (row.mediaKind != 0) {
			fStickerBackground = fill;
			_DrawMedia(row, l, fg, line);
		}

		// The sender's picture at the bottom of their run of messages.
		if (row.showAvatar) {
			bool lastOfRun = i + 1 >= fRows.size() || !fRows[i + 1].showAvatar
				|| fRows[i + 1].senderKey != row.senderKey || fRows[i + 1].id == 0;
			if (lastOfRun) {
				float size = roundf(line * 2.4f);
				BRect circle(pad * 2, l.bubble.bottom - size, pad * 2 + size - 1, l.bubble.bottom - 1);
				_DrawAvatar(row, circle);
				SetLowColor(fill);
			}
		}

		float x = l.bubble.left + pad;
		float inner = l.bubble.Width() - 2 * pad;
		rgb_color accent = ui_color(B_CONTROL_HIGHLIGHT_COLOR);
		// Names in the highlight colour, unless the theme makes it unreadable here.
		rgb_color accentText = ReadableColor(accent, fill, fg);
		if (!row.sender.IsEmpty()) {
			SetFont((&fBold));
			SetHighColor(accentText);
			DrawString(row.sender.String(), BPoint(x, l.bubble.top + pad + fh.ascent));
			SetFont((&fPlain));
		}
		if (!row.forward.IsEmpty() && !row.service) {
			BString label(row.forward);
			(&fPlain)->TruncateString(&label, B_TRUNCATE_END, inner);
			SetHighColor(accentText);
			DrawString(label.String(), BPoint(x, l.forwardTop + fh.ascent));
		}
		if ((!row.replyText.IsEmpty() || !row.replySender.IsEmpty()) && !row.service) {
			// A bar and two lines, like Paper Plane's reply block.
			float barWidth = std::max(2.0f, roundf(pad / 3));
			SetHighColor(accent);
			FillRect(BRect(x, l.replyTop, x + barWidth - 1, l.replyTop + line * 2 - 1));
			float rx = x + barWidth + pad * 0.6f;
			BString who(row.replySender);
			(&fBold)->TruncateString(&who, B_TRUNCATE_END, inner - (rx - x));
			SetFont((&fBold));
			SetHighColor(accentText);
			DrawString(who.String(), BPoint(rx, l.replyTop + fh.ascent));
			SetFont((&fPlain));
			BString what(row.replyText);
			what.ReplaceAll('\n', ' ');
			(&fPlain)->TruncateString(&what, B_TRUNCATE_END, inner - (rx - x));
			SetHighColor(fg);
			DrawString(what.String(), BPoint(rx, l.replyTop + line + fh.ascent));
		}

		if (row.service || (row.spans.empty() && row.id != fSelId)) {
			SetHighColor(row.service ? dim : fg);
			float y = l.textTop + fh.ascent;
			for (const BString& s : l.lines) {
				float lx = row.service
					? l.bubble.left + (l.bubble.Width() - StringWidth(s.String())) / 2 : x;
				DrawString(s.String(), BPoint(lx, y));
				y += line;
			}
		} else
			_DrawText(row, l, x, line, fg, fill);
		if (row.service)
			continue;

		// Reactions: "👍 3" pills, ours highlighted. A whole font size of at
		// least 11 pt: Renku's app_server misses some fallback emoji at others.
		if (!row.reactions.empty()) {
			BFont pillFont((&fPlain));
			pillFont.SetSize(std::max(11.0f, floorf((&fPlain)->Size())));
			font_height pfh;
			pillFont.GetHeight(&pfh);
			for (size_t k = 0; k < row.reactions.size() && k < l.reactions.size(); k++) {
				const MessageRow::Reaction& r = row.reactions[k];
				BRect pill = l.reactions[k];
				rgb_color pillFill = r.chosen ? accent : mix_color(fill, fg, 30);
				SetHighColor(pillFill);
				FillRoundRect(pill, pill.Height() / 2, pill.Height() / 2);
				BString label(r.emoji);
				label << " " << r.count;
				SetFont(&pillFont);
				SetLowColor(pillFill);
				SetHighColor(r.chosen ? TextOn(pillFill) : fg);
				DrawString(label.String(), BPoint(pill.left + pill.Height() / 2,
					pill.top + (pill.Height() + pfh.ascent - pfh.descent) / 2));
				SetFont((&fPlain));
				SetLowColor(fill);
			}
		}

		if (row.sponsored) {
			// Its button, outlined in the accent colour like a link.
			if (l.button.IsValid()) {
				float r = l.button.Height() / 4;
				SetHighColor(mix_color(fill, accent, 40));
				FillRoundRect(l.button, r, r);
				SetHighColor(accent);
				StrokeRoundRect(l.button, r, r);
				BString label(row.buttonText);
				fBold.TruncateString(&label, B_TRUNCATE_END, l.button.Width() - pad);
				SetFont(&fBold);
				SetLowColor(mix_color(fill, accent, 40));
				DrawString(label.String(), BPoint(
					l.button.left + (l.button.Width() - fBold.StringWidth(label.String())) / 2,
					l.button.top + (l.button.Height() + fh.ascent - fh.descent) / 2));
				SetFont(&fPlain);
				SetLowColor(fill);
			}
			// Viewed once all of it but the button is on screen.
			BRect seen(l.bubble.left, l.bubble.top, l.bubble.right,
				std::max(l.textTop + line * l.lines.size(), l.media.bottom));
			if (Bounds().Contains(seen) && fSponsoredViewed.insert(row.id).second) {
				BMessage viewed(kMsgSponsoredViewed);
				viewed.AddInt64("message_id", row.id);
				Window()->PostMessage(&viewed);
			}
		}

		// Time, "edited", and the sending state, bottom right.
		BString meta;
		if (row.edited)
			meta << "edited ";
		meta << row.time;
		if (row.outgoing)
			meta << (row.failed ? "  !" : row.pending ? "  …" : row.read ? "  ✓✓" : "  ✓");
		SetHighColor(row.failed ? ui_color(B_FAILURE_COLOR) : dim);
		DrawString(meta.String(), BPoint(l.bubble.right - pad - StringWidth(meta.String()),
			l.bubble.bottom - pad * 0.5f - fh.descent));
		SetLowColor(bg);
	}

	if (!fAtEnd || fMoreBelow) {
		// A round "down" button, with the unread count above it.
		BRect frame = _JumpButtonFrame();
		float size = frame.Width();
		BRect circle(frame.left, frame.bottom - size, frame.right, frame.bottom);
		SetDrawingMode(B_OP_ALPHA);
		SetHighColor(ui_color(B_PANEL_BACKGROUND_COLOR));
		FillEllipse(circle);
		SetHighColor(mix_color(fg, bg, 160));
		StrokeEllipse(circle);
		SetHighColor(fg);
		BPoint c(circle.left + size / 2, circle.top + size / 2);
		float a = size * 0.18f;
		SetPenSize(2);
		StrokeLine(BPoint(c.x - a, c.y - a * 0.5f), BPoint(c.x, c.y + a * 0.5f));
		StrokeLine(BPoint(c.x, c.y + a * 0.5f), BPoint(c.x + a, c.y - a * 0.5f));
		SetPenSize(1);
		if (fUnreadCount > 0) {
			BString badge;
			badge << fUnreadCount;
			font_height bfh;
			(&fPlain)->GetHeight(&bfh);
			float h = ceilf(bfh.ascent + bfh.descent) + 2;
			float w = std::max(h, (&fPlain)->StringWidth(badge.String()) + h * 0.7f);
			BRect pill(c.x - w / 2, circle.top - h / 2, c.x + w / 2, circle.top + h / 2);
			SetHighColor(ui_color(B_CONTROL_HIGHLIGHT_COLOR));
			FillRoundRect(pill, h / 2, h / 2);
			SetHighColor(TextOn(ui_color(B_CONTROL_HIGHLIGHT_COLOR)));
			SetLowColor(ui_color(B_CONTROL_HIGHLIGHT_COLOR));
			SetFont((&fPlain));
			DrawString(badge.String(), BPoint(c.x - (&fPlain)->StringWidth(badge.String()) / 2,
				pill.top + 1 + bfh.ascent));
		}
	}

	if (fUnreadMentions > 0) {
		// A round "@" button with the count, like the jump button.
		BRect frame = _MentionButtonFrame();
		float size = frame.Width();
		BRect circle(frame.left, frame.bottom - size, frame.right, frame.bottom);
		SetDrawingMode(B_OP_ALPHA);
		SetHighColor(ui_color(B_PANEL_BACKGROUND_COLOR));
		FillEllipse(circle);
		SetHighColor(mix_color(fg, bg, 160));
		StrokeEllipse(circle);
		BFont at(&fBold);
		at.SetSize(fBold.Size() * 1.4f);
		font_height afh;
		at.GetHeight(&afh);
		SetFont(&at);
		SetHighColor(fg);
		SetLowColor(ui_color(B_PANEL_BACKGROUND_COLOR));
		BPoint c(circle.left + size / 2, circle.top + size / 2);
		DrawString("@", BPoint(c.x - at.StringWidth("@") / 2, c.y + (afh.ascent - afh.descent) / 2));
		BString badge;
		badge << fUnreadMentions;
		font_height bfh;
		fPlain.GetHeight(&bfh);
		float h = ceilf(bfh.ascent + bfh.descent) + 2;
		float w = std::max(h, fPlain.StringWidth(badge.String()) + h * 0.7f);
		BRect pill(c.x - w / 2, circle.top - h / 2, c.x + w / 2, circle.top + h / 2);
		SetHighColor(ui_color(B_CONTROL_HIGHLIGHT_COLOR));
		FillRoundRect(pill, h / 2, h / 2);
		SetHighColor(TextOn(ui_color(B_CONTROL_HIGHLIGHT_COLOR)));
		SetLowColor(ui_color(B_CONTROL_HIGHLIGHT_COLOR));
		SetFont(&fPlain);
		DrawString(badge.String(), BPoint(c.x - fPlain.StringWidth(badge.String()) / 2,
			pill.top + 1 + bfh.ascent));
	}

	if (fDropTarget) {
		BRect b = Bounds().InsetByCopy(2, 2);
		SetHighColor(ui_color(B_CONTROL_HIGHLIGHT_COLOR));
		SetPenSize(3);
		StrokeRoundRect(b, pad, pad);
		SetPenSize(1);
	}
}


BString
SuggestedFileName(const MessageRow& row)
{
	static const char* const kNames[] = {"File", "Photo.jpg", "Sticker.webp",
		"Video.mp4", "GIF.mp4", "Video message.mp4", "Voice message.ogg",
		"Icon.hvif", "File"};
	// The sender's name, made safe: it's theirs to choose.
	BString name = row.fileName;
	name.ReplaceAll('/', '-');
	if (IsPlainFileName(name.String()))
		return name;
	return kNames[std::min<int32>(std::max<int32>(row.mediaKind, 0), 8)];
}
