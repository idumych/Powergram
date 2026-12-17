// SPDX-License-Identifier: GPL-3.0-or-later
// Settings: notifications and text size. Changes apply at once; Revert
// goes back to how things were when the window opened, Defaults to the
// defaults (Haiku HIG). The window tells the app with kMsgSettingsChanged.
#pragma once

#include <Messenger.h>
#include <Window.h>

class BButton;
class BCheckBox;
class BMenuField;
class BPath;

// The Deskbar item add-on (App.cpp), whose code the Desktop replicant in
// this window is too. Haiku and Renku only.
status_t FindDeskbarAddOn(BPath* path);

struct AppSettings {
	bool notifications = true;
	bool previews = true;       // the message text in notifications
	bool sound = true;          // the "Powergram …" system sounds
	int32 textSize = 1;         // 0 small, 1 normal, 2 large
	bool deskbar = true;        // the icon with the unread count in the Deskbar
	// It stays there after quitting, as a launcher (a click starts the app).
	bool deskbarStay = true;
	// Photos and videos open in Powergram's viewer rather than in the
	// system's apps (ShowImage, MediaPlayer), which many people prefer.
	bool mediaInApp = false;
	// Scrolling by dragging with a finger: DragScrollMode (TouchScroll.h).
	int32 dragScroll = 0;
	// Media in the open chat fetched without being clicked: an index into
	// kAutoDownload (0: never, not even photos).
	int32 autoDownload = 1;
	// Which kinds: kAuto* bits. A photo's bubble-sized copy isn't held to
	// the size above (only its full size is); not fetched, it shows a
	// blurred preview until it's clicked.
	enum { kAutoPhotos = 1, kAutoVideos = 2, kAutoGifs = 4, kAutoVoice = 8,
		kAutoFiles = 16, kAutoAll = 31 };
	int32 autoTypes = kAutoPhotos;

	bool operator==(const AppSettings& o) const
	{
		return notifications == o.notifications && previews == o.previews
			&& sound == o.sound && textSize == o.textSize && deskbar == o.deskbar
			&& deskbarStay == o.deskbarStay
			&& mediaInApp == o.mediaInApp && dragScroll == o.dragScroll
			&& autoDownload == o.autoDownload && autoTypes == o.autoTypes;
	}
	// Whether a pp::Media::Kind's file that big is fetched unasked; a file
	// of unknown size only when there's no limit.
	bool AutoDownloads(int32 mediaKind, int64 fileSize) const;
	// Whether photos show without a click (whatever their full size).
	bool AutoPhotos() const { return autoDownload != 0 && (autoTypes & kAutoPhotos) != 0; }
	void ToMessage(BMessage* message) const;
	static AppSettings FromMessage(const BMessage* message);
	static float Scale(int32 textSize) { return textSize == 0 ? 0.9f : textSize == 2 ? 1.2f : 1.0f; }
};

class SettingsWindow : public BWindow {
public:
	SettingsWindow(BMessenger app, const AppSettings& current);

	void MessageReceived(BMessage* message) override;
	bool QuitRequested() override;

private:
	void _Show(const AppSettings& settings);
	AppSettings _Read() const;
	void _Apply();

	BMessenger fApp;
	AppSettings fRevert;     // as when the window opened
	BCheckBox* fNotifications;
	BCheckBox* fPreviews;
	BCheckBox* fSound;
	BCheckBox* fDeskbar;
	BCheckBox* fDeskbarStay;
	BMenuField* fTextSize;
	BMenuField* fMediaOpen;
	BMenuField* fDragScroll;
	BMenuField* fAutoDownload;
	BCheckBox* fAutoTypes[5];  // one per kAuto* bit, in bit order
	BButton* fRevertButton;
	BButton* fDefaultsButton;
};
