// SPDX-License-Identifier: GPL-3.0-or-later
#include "SettingsWindow.h"

#include <Button.h>
#include <CheckBox.h>
#include <LayoutBuilder.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <PopUpMenu.h>
#include <StringView.h>
#include <image.h>
#include <Path.h>

#include <cmath>
#include <cstdint>

#include "../core/ChatHistory.h"
#include "Messages.h"

namespace {

enum {
	kMsgChanged = 'schg',
	kMsgRevert = 'srev',
	kMsgDefaults = 'sdef'
};

const char* kSizes[] = {"Small", "Normal", "Large"};
// The "Open photos and videos" choices, in AppSettings::mediaInApp order.
const char* kMediaOpen[] = {"In their own apps (ShowImage, MediaPlayer)", "In Powergram"};
// The "Scroll by dragging" choices, in DragScrollMode order.
const char* kDragScroll[] = {"With a touch screen", "With a touch screen or the mouse",
	"Never"};
// The "Download media automatically" choices and the largest file each
// one fetches unasked, in AppSettings::autoDownload order.
const char* kAutoDownload[] = {"Never", "Up to 10 MB", "Up to 100 MB", "Any size"};
const int64 kAutoLimits[] = {0, 10 * 1024 * 1024, 100 * 1024 * 1024, INT64_MAX};
const int32 kAutoDownloadCount = 4;
// The check boxes under it, in kAuto* bit order, and where each sits in
// their grid (column, row).
const char* kAutoTypes[] = {"Photos", "Videos and video messages", "GIFs",
	"Voice messages", "Files"};
const int32 kAutoTypeCell[][2] = {{0, 0}, {0, 1}, {1, 0}, {1, 1}, {0, 2}};

} // namespace


bool
AppSettings::AutoDownloads(int32 mediaKind, int64 fileSize) const
{
	int32 type;
	switch (mediaKind) {
		case pp::Media::kPhoto: type = kAutoPhotos; break;
		case pp::Media::kVideo:
		case pp::Media::kVideoNote: type = kAutoVideos; break;
		case pp::Media::kAnimation: type = kAutoGifs; break;
		case pp::Media::kVoice: type = kAutoVoice; break;
		default: type = kAutoFiles;
	}
	if ((autoTypes & type) == 0)
		return false;
	if (autoDownload <= 0 || autoDownload >= kAutoDownloadCount)
		return false;
	int64 limit = kAutoLimits[autoDownload];
	return fileSize > 0 ? fileSize <= limit : limit == INT64_MAX;
}


void
AppSettings::ToMessage(BMessage* message) const
{
	message->AddBool("notifications", notifications);
	message->AddBool("previews", previews);
	message->AddBool("sound", sound);
	message->AddInt32("text_size", textSize);
	message->AddBool("deskbar", deskbar);
	message->AddBool("deskbar_stay", deskbarStay);
	message->AddBool("media_in_app", mediaInApp);
	message->AddInt32("drag_scroll", dragScroll);
	message->AddInt32("auto_download", autoDownload);
	message->AddInt32("auto_download_types", autoTypes);
}


AppSettings
AppSettings::FromMessage(const BMessage* message)
{
	AppSettings s;
	s.notifications = message->GetBool("notifications", true);
	s.previews = message->GetBool("previews", true);
	s.sound = message->GetBool("sound", true);
	s.textSize = message->GetInt32("text_size", 1);
	s.deskbar = message->GetBool("deskbar", true);
	s.deskbarStay = message->GetBool("deskbar_stay", true);
	s.mediaInApp = message->GetBool("media_in_app", false);
	s.dragScroll = message->GetInt32("drag_scroll", 0);
	s.autoDownload = message->GetInt32("auto_download", s.autoDownload);
	if (message->HasInt32("auto_download_types"))
		s.autoTypes = message->GetInt32("auto_download_types", s.autoTypes);
	else if (message->HasInt32("auto_download")) {
		// Saved before the check boxes, when photos always loaded and the
		// menu was for the rest.
		if (s.autoDownload == 0)
			s.autoDownload = 1;
		else
			s.autoTypes = kAutoAll;
	}
	return s;
}


SettingsWindow::SettingsWindow(BMessenger app, const AppSettings& current)
	:
	BWindow(BRect(0, 0, 300, 200), "Settings", B_TITLED_WINDOW,
		B_NOT_ZOOMABLE | B_NOT_RESIZABLE | B_AUTO_UPDATE_SIZE_LIMITS | B_CLOSE_ON_ESCAPE),
	fApp(app),
	fRevert(current)
{
	fNotifications = new BCheckBox("notifications", "Show notifications for new messages",
		new BMessage(kMsgChanged));
	fPreviews = new BCheckBox("previews", "Show the message text in notifications",
		new BMessage(kMsgChanged));
	fSound = new BCheckBox("sound", "Play sounds for new messages and mentions",
		new BMessage(kMsgChanged));
	fDeskbar = new BCheckBox("deskbar", "Show Powergram in the Deskbar with the unread count",
		new BMessage(kMsgChanged));
	fDeskbarStay = new BCheckBox("deskbar stay", "Keep it there after quitting",
		new BMessage(kMsgChanged));
	fDeskbarStay->SetToolTip("A click on it starts Powergram");
	BPopUpMenu* sizes = new BPopUpMenu("sizes");
	for (int32 i = 0; i < 3; i++)
		sizes->AddItem(new BMenuItem(kSizes[i], new BMessage(kMsgChanged)));
	fTextSize = new BMenuField("text size", "Text size:", sizes);
	BPopUpMenu* mediaOpen = new BPopUpMenu("media open");
	for (int32 i = 0; i < 2; i++)
		mediaOpen->AddItem(new BMenuItem(kMediaOpen[i], new BMessage(kMsgChanged)));
	fMediaOpen = new BMenuField("media open", "Open photos and videos:", mediaOpen);
	BPopUpMenu* dragScroll = new BPopUpMenu("drag scroll");
	for (int32 i = 0; i < 3; i++)
		dragScroll->AddItem(new BMenuItem(kDragScroll[i], new BMessage(kMsgChanged)));
	fDragScroll = new BMenuField("drag scroll", "Scroll by dragging:", dragScroll);
	fDragScroll->SetToolTip("Drag lists and chats with a finger, as on a phone; a tap "
		"still clicks");
	BPopUpMenu* autoDownload = new BPopUpMenu("auto download");
	for (int32 i = 0; i < kAutoDownloadCount; i++)
		autoDownload->AddItem(new BMenuItem(kAutoDownload[i], new BMessage(kMsgChanged)));
	fAutoDownload = new BMenuField("auto download", "Download media automatically:",
		autoDownload);
	fAutoDownload->SetToolTip("Fetch the photos, videos, GIFs, files and voice messages "
		"in the chat you're reading before you click them");
	for (int32 i = 0; i < 5; i++)
		fAutoTypes[i] = new BCheckBox(kAutoTypes[i], kAutoTypes[i], new BMessage(kMsgChanged));
	fAutoTypes[0]->SetToolTip("Off: a blurred preview until you click it");
	BLayoutBuilder::Grid<> autoTypes(B_USE_DEFAULT_SPACING, 0);
	autoTypes.SetInsets(B_USE_ITEM_INSETS, 0, 0, 0);
	for (int32 i = 0; i < 5; i++)
		autoTypes.Add(fAutoTypes[i], kAutoTypeCell[i][0], kAutoTypeCell[i][1]);
	BStringView* soundHint = new BStringView("sound hint",
		"The sounds are chosen in the Sounds preferences.");
	soundHint->SetHighUIColor(B_PANEL_TEXT_COLOR, B_DARKEN_2_TINT);
	// The Desktop replicant: the Deskbar item's view, from its add-on, with
	// a handle to drag it out by. Loaded once and kept: a replicant copied
	// from it lives on in the app only while this window is open, but its
	// code must not go away under it.
	BView* replicant = nullptr;
#if !defined(APP_COSMOE) && !defined(APP_VOS)
	static image_id sAddOn = -1;
	BPath addOn;
	if (sAddOn < 0 && FindDeskbarAddOn(&addOn) == B_OK)
		sAddOn = load_add_on(addOn.Path());
	BView* (*instantiate)(float) = nullptr;
	if (sAddOn >= 0 && get_image_symbol(sAddOn, "instantiate_powergram_replicant",
			B_SYMBOL_TYPE_TEXT, (void**)&instantiate) == B_OK) {
		float side = roundf(be_plain_font->Size() * 3);
		replicant = instantiate(side);
		replicant->SetExplicitSize(BSize(side - 1, side - 1));
	}
#endif
	BView* replicantSlot = replicant != nullptr ? replicant : new BView("no replicant", 0);
	BStringView* replicantHint = new BStringView("replicant hint",
		"Drag the handle to the Desktop to keep the unread count there.");
	replicantHint->SetHighUIColor(B_PANEL_TEXT_COLOR, B_DARKEN_2_TINT);
	fRevertButton = new BButton("revert", "Revert", new BMessage(kMsgRevert));
	fDefaultsButton = new BButton("defaults", "Defaults", new BMessage(kMsgDefaults));

	BLayoutBuilder::Group<>(this, B_VERTICAL)
		.SetInsets(B_USE_WINDOW_INSETS)
		.Add(fNotifications)
		.AddGroup(B_VERTICAL, 0)
			.SetInsets(B_USE_ITEM_INSETS, 0, 0, 0)
			.Add(fPreviews)
		.End()
		.Add(fSound)
		.AddGroup(B_VERTICAL, 0)
			.SetInsets(B_USE_ITEM_INSETS, 0, 0, 0)
			.Add(soundHint)
		.End()
		.Add(fDeskbar)
		.AddGroup(B_VERTICAL, 0)
			.SetInsets(B_USE_ITEM_INSETS, 0, 0, 0)
			.Add(fDeskbarStay)
		.End()
		.AddGroup(B_HORIZONTAL)
			.SetInsets(B_USE_ITEM_INSETS, 0, 0, 0)
			.Add(replicantSlot)
			.Add(replicantHint)
			.AddGlue()
		.End()
		.AddGrid(B_USE_DEFAULT_SPACING, B_USE_SMALL_SPACING)
			.AddMenuField(fTextSize, 0, 0)
			.AddMenuField(fMediaOpen, 0, 1)
			.AddMenuField(fDragScroll, 0, 2)
			.AddMenuField(fAutoDownload, 0, 3)
		.End()
		.AddGroup(B_HORIZONTAL, 0)
			.Add(autoTypes.View())
			.AddGlue()
		.End()
		.AddGroup(B_HORIZONTAL)
			.Add(fDefaultsButton)
			.Add(fRevertButton)
			.AddGlue()
		.End();
#ifdef APP_COSMOE
	// On Linux the tray icon is part of the app and goes when it quits.
	fDeskbarStay->Hide();
#endif
	if (replicant == nullptr) {
		replicantSlot->Hide();
		replicantHint->Hide();
	}
	_Show(current);
	CenterOnScreen();
}


void
SettingsWindow::_Show(const AppSettings& s)
{
	fNotifications->SetValue(s.notifications);
	fPreviews->SetValue(s.previews);
	fPreviews->SetEnabled(s.notifications);
	fSound->SetValue(s.sound);
	fDeskbar->SetValue(s.deskbar);
	fDeskbarStay->SetValue(s.deskbarStay);
	fDeskbarStay->SetEnabled(s.deskbar);
	if (BMenuItem* item = fTextSize->Menu()->ItemAt(s.textSize))
		item->SetMarked(true);
	if (BMenuItem* item = fMediaOpen->Menu()->ItemAt(s.mediaInApp ? 1 : 0))
		item->SetMarked(true);
	if (BMenuItem* item = fDragScroll->Menu()->ItemAt(s.dragScroll))
		item->SetMarked(true);
	if (BMenuItem* item = fAutoDownload->Menu()->ItemAt(s.autoDownload))
		item->SetMarked(true);
	for (int32 i = 0; i < 5; i++) {
		fAutoTypes[i]->SetValue((s.autoTypes & (1 << i)) != 0);
		fAutoTypes[i]->SetEnabled(s.autoDownload != 0);
	}
	fRevertButton->SetEnabled(!(s == fRevert));
	fDefaultsButton->SetEnabled(!(s == AppSettings()));
}


AppSettings
SettingsWindow::_Read() const
{
	AppSettings s;
	s.notifications = fNotifications->Value() == B_CONTROL_ON;
	s.previews = fPreviews->Value() == B_CONTROL_ON;
	s.sound = fSound->Value() == B_CONTROL_ON;
	s.deskbar = fDeskbar->Value() == B_CONTROL_ON;
	s.deskbarStay = fDeskbarStay->Value() == B_CONTROL_ON;
	BMenuItem* marked = fTextSize->Menu()->FindMarked();
	s.textSize = marked != nullptr ? fTextSize->Menu()->IndexOf(marked) : 1;
	marked = fMediaOpen->Menu()->FindMarked();
	s.mediaInApp = marked != nullptr && fMediaOpen->Menu()->IndexOf(marked) == 1;
	marked = fDragScroll->Menu()->FindMarked();
	s.dragScroll = marked != nullptr ? fDragScroll->Menu()->IndexOf(marked) : 0;
	marked = fAutoDownload->Menu()->FindMarked();
	s.autoDownload = marked != nullptr ? fAutoDownload->Menu()->IndexOf(marked) : 0;
	s.autoTypes = 0;
	for (int32 i = 0; i < 5; i++)
		if (fAutoTypes[i]->Value() == B_CONTROL_ON)
			s.autoTypes |= 1 << i;
	return s;
}


void
SettingsWindow::_Apply()
{
	AppSettings s = _Read();
	_Show(s);
	BMessage changed(kMsgSettingsChanged);
	s.ToMessage(&changed);
	fApp.SendMessage(&changed);
}


void
SettingsWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgChanged:
			_Apply();
			break;
		case kMsgRevert:
			_Show(fRevert);
			_Apply();
			break;
		case kMsgDefaults:
			_Show(AppSettings());
			_Apply();
			break;
		default:
			BWindow::MessageReceived(message);
	}
}


bool
SettingsWindow::QuitRequested()
{
	BMessage closed(kMsgSettingsClosed);
	fApp.SendMessage(&closed);
	return true;
}
