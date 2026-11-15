// SPDX-License-Identifier: GPL-3.0-or-later
// The open chat's messages as bubbles, like Paper Plane's chat history:
// incoming on the left with the sender's name, outgoing on the right.
// Lays out word-wrapped text itself so it reflows when the window resizes.
#pragma once

#include <String.h>
#include <View.h>

#include <list>
#include <map>
#include <set>

#include <string>
#include <unordered_map>
#include <vector>

#include "../core/Format.h"

struct MessageRow {
	int64 id;
	BString sender;     // empty for outgoing and private chats
	BString text;
	BString time;
	bool outgoing;
	bool read;          // outgoing and read by the other side
	bool pending;
	bool failed;
	bool edited;
	bool service;       // also date separators (id 0)
	BString forward;    // "Forwarded from …", or empty
	BString replySender;
	BString replyText;  // empty without a reply
	int64 replyTo;      // the answered message in this chat; 0 if none or elsewhere

	// pp::Media::Kind: 0 none, 1 photo, 2 sticker, 3 video, 4 GIF,
	// 5 round video message, 6 voice message, 7 Haiku vector icon (HVIF),
	// 8 document or music file.
	int32 mediaKind;
	int32 duration;             // videos and voice messages, seconds
	std::string waveform;       // voice messages: a 0..31 level per byte
	BString imagePath;          // downloaded image, or empty for now
	std::string minithumbnail;  // tiny JPEG, drawn blurred meanwhile
	int32 mediaWidth;
	int32 mediaHeight;
	bool spoiler;               // hidden until clicked
	bool secret;                // self-destructing: hidden until opened
	BString emoji;              // a sticker without an image
	BString animationPath;      // an animated sticker's file, once here
	int32 animationFormat;      // StickerPlayer::Format, 0 for none
	BString fileName;           // what Save As suggests
	BString fileTitle;          // a document's card: its name, or the song
	BString fileType;           // its MIME type, for the icon
	int64 fileSize;
	int64 fileDone;             // bytes here so far, -1 when not asked for

	// Groups: the sender's picture beside their incoming messages, drawn
	// once per run of messages from the same sender.
	bool showAvatar;
	int64 senderKey;            // runs are messages with the same key
	BString avatarPath;         // downloaded picture, or empty
	std::string avatarPreview;  // its tiny JPEG meanwhile
	BString avatarInitials;     // without any picture

	std::vector<pp::Span> spans; // formatting and links in `text`

	struct Reaction {
		BString emoji;
		int32 count;
		bool chosen;
		BString who;    // "Ann, Bob and 3 others"; empty if not known
	};
	std::vector<Reaction> reactions;

	// A channel's sponsored message: `sender` is its title, `time` its
	// label ("Sponsored"); clicks and views go to kMsgSponsored*.
	bool sponsored = false;
	BString buttonText;         // drawn as a button below the text
	bool canReport = false;     // its menu: "Report ad…"
	BString about;              // and "About this ad…", if not empty
};

// What Save As and a drag to Tracker call the file: the sender's name for
// it, or one for its kind.
BString SuggestedFileName(const MessageRow& row);

class BBitmap;
class BMessageRunner;
class StickerPlayer;

class MessageView : public BView {
public:
	MessageView();

	// scrollTo: a message to show at the top (the first unread one).
	void SetMessages(const std::vector<MessageRow>& rows, bool scrollToEnd,
		int64 scrollTo = 0);
	// The jump-to-latest button: whether newer messages aren't loaded, and
	// the chat's unread count for its badge.
	void SetMoreBelow(bool moreBelow);
	// Text size relative to the system font (1.0 = the same).
	void SetTextScale(float scale);
	// Outlines a message (the search result on screen); 0 for none.
	void SetHighlight(int64 id);
	void SetUnreadCount(int32 count);
	// Unread mentions of the user: an "@" button over the jump button.
	void SetUnreadMentions(int32 count);
	// The voice message playing (0: none) and how far it's got.
	void SetVoiceProgress(int64 id, float progress);
	void SetEmptyText(const char* text);

	void Draw(BRect updateRect) override;
	void FrameResized(float width, float height) override;
	void AttachedToWindow() override;
	void ScrollTo(BPoint where) override;
	void MouseDown(BPoint where) override;
	void MouseUp(BPoint where) override;
	void KeyDown(const char* bytes, int32 count) override;
	void DetachedFromWindow() override;
	void MessageReceived(BMessage* message) override;
	void MouseMoved(BPoint where, uint32 transit, const BMessage* drag) override;

	const MessageRow* Row(int64 id) const;
	// The selected text, if there's any (in message `id`, if not 0).
	BString SelectedText(int64 id = 0);
	void ClearSelection() { _SetSelection(0, 0, 0); }
	// Scrolls so that message `id` is at the top (tests, jump to message).
	void ScrollToMessage(int64 id);
	// Page Up (-1) or Page Down (1): the scroll bar's large step.
	void ScrollPage(int32 direction);
	// The last message visible at the bottom and its distance from the
	// bottom edge (0 when at the end); for tests.
	int64 BottomMessage(float* fromBottom, bool* atEnd) const;
	// Message `id`'s bubble in view coordinates, invalid if it isn't
	// there; for tests.
	BRect Frame(int64 id) const;

private:
	struct Layout {
		BRect bubble;
		std::vector<BString> lines;
		float textTop;
		float forwardTop;   // baseline area of the "Forwarded from" line
		float replyTop;     // top of the reply block
		BRect reply;        // the reply block, for clicks (invalid: none)
		BRect media;        // where the photo or sticker goes
		std::vector<int32> lineChars;  // first character of each line
		struct Link {
			BRect frame;
			std::string url;
		};
		std::vector<Link> links;       // clickable, in view coordinates
		std::vector<BRect> spoilers;   // hidden text, shown when clicked
		std::vector<BRect> reactions;  // a pill per reaction, view coordinates
		BRect title;       // sponsored messages: the title, and the button
		BRect button;      // (invalid when there's none)
	};

	// Character widths of a string, measured once with one app_server call
	// (GetEscapements) and cached: StringWidth per candidate line cost
	// 1.8 s for 300 messages and stalled the whole desktop.
	struct Measured {
		std::vector<int32> offsets;   // byte offset of each character, + end
		std::vector<float> widths;    // width of each character
		float total = 0;
	};

	// Where the reader is, kept across re-layouts: at the end, or the last
	// message visible at the bottom and its distance from the bottom edge.
	// Chats stay anchored at the bottom, like Telegram's.
	struct Anchor {
		bool atEnd = true;
		int64 id = 0;
		float fromBottom = 0;
	};
	Anchor _SaveAnchor(float viewBottom) const;
	void _RestoreAnchor(const Anchor& anchor);

	// `box`: where it's drawn, which sets how big it's kept.
	BBitmap* _Bitmap(const MessageRow& row, BRect box, bool* blurred, bool round = false);
	void _DrawVoice(const MessageRow& row, BRect box, rgb_color fg, float line);
	void _DrawIcon(const MessageRow& row, BRect box, rgb_color fg);
	void _DrawFile(const MessageRow& row, BRect box, rgb_color fg, float line);
	BBitmap* _TypeIcon(const BString& type, const BString& name, int32 side);
	void _DrawMedia(const MessageRow& row, const Layout& layout, rgb_color fg,
		float line);
	void _DrawAvatar(const MessageRow& row, BRect circle);
	BBitmap* _AvatarBitmap(const MessageRow& row, BRect circle);
	void _ClearBitmaps();

	void _Relayout();
	void _UpdateScrollBar();
	const Measured& _Measure(const BString& text, bool bold);
	float _Width(const BString& text, bool bold = false)
		{ return _Measure(text, bold).total; }
	// Character widths of a formatted message (each run in its own font).
	const Measured& _MeasureRow(const MessageRow& row);
	std::vector<BString> _Wrap(const BString& text, const Measured& m, float width,
		float* widest, std::vector<int32>* lineChars);
	void _FontFor(uint32 style, BFont* font) const;
	void _DrawText(const MessageRow& row, const Layout& l, float x, float line,
		rgb_color fg, rgb_color fill);

	std::vector<MessageRow> fRows;
	std::vector<Layout> fLayout;
	float fContentHeight;
	BString fEmptyText;
	std::unordered_map<std::string, Measured> fMeasured;
	// Reaction pill labels ("👍 3"), measured in the pill font: one
	// app_server call each, for every reaction on every re-layout, otherwise.
	std::map<std::string, float> fPillWidths;
	// Decoded images by path ("mini:<id>" for inline previews), most
	// recently used first, at most kBitmapBudget bytes of them.
	struct Cached {
		BBitmap* bitmap = nullptr;   // nullptr: doesn't decode, not tried again
		std::list<std::string>::iterator order;
		bool shrunk = false;         // smaller than the file: drawn bigger, decode again
	};
	// The cached image for `key` (marked as just used), or nullptr in
	// `*found` false if there's none.
	BBitmap* _Cached(const std::string& key, bool* found, bool* shrunk = nullptr);
	// Keeps `bitmap` (owned from now on), then drops the least recently
	// used past the budget.
	void _Cache(const std::string& key, BBitmap* bitmap, bool shrunk);
	void _Uncache(const std::string& key);
	std::map<std::string, Cached> fBitmaps;
	std::map<std::string, BBitmap*> fIcons;  // HVIF files, by path and size
	std::list<std::string> fBitmapOrder;
	size_t fBitmapBytes = 0;
	std::set<int64> fRevealed;  // spoilers clicked open

	// Animated stickers on screen, by file: each plays while it's drawn,
	// and a timer redraws them; ones not drawn for a while are dropped.
	struct Playing {
		StickerPlayer* player = nullptr;   // nullptr: the file can't be played
		bigtime_t lastDrawn = 0;
		// Where it was drawn last, and the colour behind it there.
		struct Spot {
			BRect frame;
			rgb_color background;
		};
		std::vector<Spot> spots;
	};
	const BBitmap* _StickerFrame(const MessageRow& row, BRect box);
	void _AnimationTick();
	void _DrawStickerSpot(Playing& playing, const Playing::Spot& spot, bigtime_t now);
	void _ClearPlayers();
	std::map<std::string, Playing> fPlaying;
	rgb_color fStickerBackground;      // behind the media being drawn
	// A frame is composed here (background, then the sticker) and copied
	// to the view in one go: invalidating would erase it first, and the
	// sticker flickered.
	BBitmap* fCompose = nullptr;
	BView* fComposeView = nullptr;
	BMessageRunner* fAnimationRunner = nullptr;
	bigtime_t fAnimationInterval = 0;

	// Text selection, within one message, in characters of its Measured.
	int32 _IndexOf(int64 id) const;
	int32 _CharAt(size_t index, BPoint where);
	BRect _TextFrame(size_t index) const;
	float _LineHeight() const;
	void _SetSelection(int64 id, int32 anchor, int32 end);
	int64 fSelId = 0;
	int32 fSelAnchor = 0;
	int32 fSelEnd = 0;
	bool fSelecting = false;
	std::string fPendingLink;   // pressed; opened on release unless dragged
	int64 fPendingSponsored = 0; // the sponsored message fPendingLink is in
	std::set<int64> fSponsoredViewed;  // views reported
	void _SponsoredClick(int64 id, const std::string& url, bool media);
	BPoint fPressPoint;
	int64 fPendingMedia = 0;    // pressed; opened on release, or dragged out
	int64 fDraggedMedia = 0;    // dragged to Tracker, waiting for where
	bool fPendingTextDrag = false;  // pressed in the selection; dragged out if moved
	int64 fDraggedTextId = 0;   // the selection dragged to Tracker, and its text
	BString fDraggedText;
	int fCursor = 0;            // 0 default, 1 text, 2 link
	BString fTip;               // the tooltip shown: who reacted
	bool fDropTarget;           // files are being dragged over us
	bool fMoreBelow = false;
	int64 fHighlight = 0;
	int64 fVoiceId = 0;
	float fVoiceProgress = 0;
	BFont fPlain;     // the system fonts at the chosen text size
	BFont fBold;
	BFont fFixed;
	int32 fUnreadCount = 0;
	BRect _JumpButtonFrame() const;
	BRect _MentionButtonFrame() const;
	int32 fUnreadMentions = 0;
	bool fAtEnd;
	bool fRelayouting;    // our own scrolling: not the reader's
	float fLastHeight;    // height at the last layout, for FrameResized
};
