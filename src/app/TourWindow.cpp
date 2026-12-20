// SPDX-License-Identifier: GPL-3.0-or-later
#include "TourWindow.h"

#include <Application.h>
#include <Button.h>
#include <CheckBox.h>
#include <Clipboard.h>
#include <Directory.h>
#include <FindDirectory.h>
#include <GradientLinear.h>
#include <LayoutBuilder.h>
#include <Messenger.h>
#include <Path.h>
#include <Roster.h>
#include <String.h>
#include <StringView.h>
#include <TextView.h>
#include <Window.h>

#include <math.h>
#include <string.h>

#include "HelpWindow.h"
#include "Messages.h"

namespace {

const uint32 kMsgTourStart = 'TStr';
const uint32 kMsgTourBack = 'TBck';
const uint32 kMsgTourNext = 'TNxt';
const uint32 kMsgTourShowMe = 'TShw';
const uint32 kMsgTourActivate = 'TAct';

enum Action {
	kNoAction, kCopyQuery, kShowHome, kShowChatFiles, kShowSettings, kCopyScripting
};

struct Step {
	const char*	title;
	const char*	text;
	Action		action;
};

const Step kSteps[] = {
#ifdef PG_HAIKU_FEATURES
	{ "Saved files remember their chat",
		"A file you save from a chat, with Save as… or by dragging it "
		"out, keeps the chat, the sender, the caption and the time as "
		"attributes. Tracker's Find window finds them by formula, such as "
		"Powergram:from == \"Ann*\", and Show in Tracker in a message's menu "
		"finds the copy wherever it went.\n\nShow me copies a formula for "
		"every file saved from a chat and opens Find: choose \"by formula\" "
		"and paste it.",
		kCopyQuery },
#endif
#ifdef PG_TRACKER_FEATURES
	{ "Drag things out of a chat",
		"Press on a photo, a video or a file and drag it to a Tracker "
		"window or the Desktop: it's saved there. Select some text and "
		"drag the selection to make a text file of it. Drag the picture in "
		"a private chat's Info window (Alt+I) to make a People file.",
		kNoAction },
#endif
#ifdef PG_HAIKU_FEATURES
	{ "Send files from Tracker",
		"Select files in Tracker, right-click, and choose Add-ons > "
		"Powergram…: Powergram asks which chat they go to, and starts "
		"if it isn't running.\n\nShow me opens your home folder to try it.",
		kShowHome },
#endif
#ifdef PG_TRACKER_FEATURES
	{ "Your chats are files",
		"Each chat of your main list is a small file whose attributes are "
		"its unread count, last message and time, kept up to date the way "
		"BeMail keeps mail. Tracker shows them as columns (Attributes > "
		"Telegram chat); double-click one to open the chat. A query for "
		"Powergram:unread > 0 lists what's waiting.\n\nShow me opens the "
		"Chats folder.",
		kShowChatFiles },
#endif
#ifdef PG_HAIKU_FEATURES
	{ "The unread count on your Desktop",
		"Settings shows the Deskbar icon with a small handle at its lower "
		"left: drag the handle to the Desktop and the unread count stays "
		"there, also after Powergram quits. The handle shows while "
		"Deskbar's \"Show replicants\" is on.\n\nShow me opens Settings.",
		kShowSettings },
#endif
#ifdef PG_TRACKER_FEATURES
	{ "tg: links open here",
		"Telegram's tg: links, clicked in a browser, a mail or a document, "
		"open in Powergram. FileTypes (application/x-vnd.Be.URL.tg) gives "
		"them to another application if you'd rather.",
		kNoAction },
#endif
#ifdef PG_HAIKU_FEATURES
	{ "Scripting with hey",
		"Scripts can ask Powergram for the unread count, list your chats, "
		"open one or send it a message:\n\n"
		"    hey Powergram get UnreadCount\n"
		"    hey Powergram do Chat \"Ann Lee\"\n\n"
		"Show me copies these and more to the clipboard.",
		kCopyScripting },
#endif
#ifdef APP_COSMOE
	{ "New on Linux in 0.2.22",
		"Paste pictures and files copied in other applications into a "
		"chat, and, on X11, drop files from your file manager on Powergram "
		"to send them.",
		kNoAction },
#endif
	{ "Help is in the Help menu",
#ifdef PG_TRACKER_FEATURES
		"Help > " PG_HELP_TITLE "… tells all this in more detail, "
		"and Help > What's new… brings this tour back.",
#else
		"Help > What's new… brings this tour back.",
#endif
		kNoAction },
};
const int32 kStepCount = sizeof(kSteps) / sizeof(kSteps[0]);


// The start button: Telegram blue, a pill with a white paper plane taking
// off from its left end.
class PaperPlaneButton : public BButton {
public:
	PaperPlaneButton(const char* name, const char* label, BMessage* message)
		:
		BButton(name, label, message)
	{
		SetFont(be_bold_font);
	}

	void Draw(BRect) override
	{
		const rgb_color kSky = {64, 179, 230, 255};
		const rgb_color kBlue = {34, 158, 217, 255};
		const rgb_color kDeep = {22, 120, 176, 255};
		BRect bounds = Bounds();
		SetHighColor(ViewColor());
		FillRect(bounds);

		bool pressed = Value() == B_CONTROL_ON;
		BRect face = bounds.InsetByCopy(1, 1);
		float radius = face.Height() / 2;
		BGradientLinear sky(face.LeftTop(), face.LeftBottom());
		sky.AddColor(pressed ? kBlue : kSky, 0);
		sky.AddColor(pressed ? kDeep : kBlue, 255);
		FillRoundRect(face, radius, radius, sky);
		SetHighColor(IsFocus() && Window()->IsActive()
			? ui_color(B_KEYBOARD_NAVIGATION_COLOR) : kDeep);
		StrokeRoundRect(face, radius, radius);

		// The plane, as wide as the text is tall
		font_height height;
		GetFontHeight(&height);
		float side = ceilf(height.ascent + height.descent);
		float shift = pressed ? 1 : 0;
		BPoint at(face.left + radius * 0.8f + shift,
			floorf(face.top + (face.Height() - side) / 2) + shift);
		BPoint wing[] = {
			at + BPoint(0, side * 0.45f), at + BPoint(side, 0),
			at + BPoint(side * 0.62f, side * 0.95f),
			at + BPoint(side * 0.40f, side * 0.62f)
		};
		BPoint fold[] = {
			at + BPoint(side * 0.40f, side * 0.62f), at + BPoint(side, 0),
			at + BPoint(side * 0.44f, side * 0.92f)
		};
		SetHighColor(255, 255, 255);
		FillPolygon(wing, 4);
		SetHighColor(196, 228, 246);
		FillPolygon(fold, 3);

		float textLeft = at.x + side + be_plain_font->Size() * 0.5f;
		float width = StringWidth(Label());
		BPoint where(floorf(textLeft + (face.right - radius * 0.8f - textLeft
				- width) / 2) + shift,
			floorf(face.top + (face.Height() + height.ascent
				- height.descent) / 2) + shift);
		SetDrawingMode(B_OP_OVER);
		SetHighColor(kDeep);
		DrawString(Label(), where + BPoint(0, 1));
		SetHighColor(255, 255, 255);
		DrawString(Label(), where);
		SetDrawingMode(B_OP_COPY);
	}

	// One size for all three: BButton's preferred size leaves no room for
	// the plane, and on Renku the layout gave the button that width, so the
	// plane covered the label.
	BSize MinSize() override { return _Size(); }
	BSize PreferredSize() override { return _Size(); }
	BSize MaxSize() override { return _Size(); }

private:
	// Matches Draw(): rounded end, plane, gap, label, rounded end.
	BSize _Size()
	{
		font_height height;
		GetFontHeight(&height);
		float side = ceilf(height.ascent + height.descent);
		float h = ceilf(BButton::MinSize().height + 4);
		float radius = (h - 2) / 2;
		float w = 2 + radius * 0.8f * 2 + side + be_plain_font->Size() * 0.5f
			+ StringWidth(Label()) + be_plain_font->Size() * 1.5f;
		return BSize(ceilf(w), h);
	}
};


void
show_folder(const BPath& folder)
{
	create_directory(folder.Path(), 0755);
	entry_ref ref;
	if (get_ref_for_path(folder.Path(), &ref) == B_OK)
		be_roster->Launch(&ref);
}


void
copy_text(const char* text)
{
	if (!be_clipboard->Lock())
		return;
	be_clipboard->Clear();
	be_clipboard->Data()->AddData("text/plain", B_MIME_TYPE, text, strlen(text));
	be_clipboard->Commit();
	be_clipboard->Unlock();
}


class TourWindow : public BWindow {
public:
	explicit TourWindow(bool dontShowAgain)
		:
		BWindow(BRect(0, 0, 400, 260), "What's new in " APP_NAME, B_TITLED_WINDOW,
			B_NOT_ZOOMABLE | B_NOT_RESIZABLE | B_AUTO_UPDATE_SIZE_LIMITS
				| B_CLOSE_ON_ESCAPE),
		fStep(-1)
	{
		fTitle = new BStringView("title", "");
		BFont font(be_bold_font);
		font.SetSize(font.Size() * 1.4f);
		fTitle->SetFont(&font);

		fText = new BTextView("text");
		fText->MakeEditable(false);
		fText->MakeSelectable(false);
		fText->SetWordWrap(true);
		fText->SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
		fText->SetExplicitMinSize(BSize(be_plain_font->StringWidth("m") * 34,
			be_plain_font->Size() * 13));

		fDontShow = new BCheckBox("don't show", "Don't show this again", nullptr);
		fDontShow->SetValue(dontShowAgain ? B_CONTROL_ON : B_CONTROL_OFF);
		fPage = new BStringView("page", "");

		fSkip = new BButton("skip", "Skip", new BMessage(B_QUIT_REQUESTED));
		fStart = new PaperPlaneButton("start", "Show me around",
			new BMessage(kMsgTourStart));
		fBack = new BButton("back", "Back", new BMessage(kMsgTourBack));
		fShowMe = new BButton("show me", "Show me", new BMessage(kMsgTourShowMe));
		fNext = new BButton("next", "Next", new BMessage(kMsgTourNext));

		BLayoutBuilder::Group<>(this, B_VERTICAL)
			.SetInsets(B_USE_WINDOW_SPACING)
			.Add(fTitle)
			.Add(fText)
			.AddGroup(B_HORIZONTAL)
				.Add(fDontShow)
				.AddGlue()
				.Add(fPage)
			.End()
			.AddGroup(B_HORIZONTAL)
				.Add(fSkip)
				.Add(fBack)
				.AddGlue()
				.Add(fShowMe)
				.Add(fStart)
				.Add(fNext)
			.End();
		_ShowStep(-1);
		CenterOnScreen();
	}

	bool QuitRequested() override
	{
		BMessage done(kMsgTourDone);
		done.AddBool("don't show", fDontShow->Value() == B_CONTROL_ON);
		be_app->PostMessage(&done);
		return true;
	}

	void MessageReceived(BMessage* message) override
	{
		switch (message->what) {
			case kMsgTourStart:
				_ShowStep(0);
				break;
			case kMsgTourBack:
				if (fStep > 0)
					_ShowStep(fStep - 1);
				break;
			case kMsgTourNext:
				if (fStep + 1 < kStepCount)
					_ShowStep(fStep + 1);
				else
					PostMessage(B_QUIT_REQUESTED);
				break;
			case kMsgTourShowMe:
				if (fStep >= 0)
					_ShowMe(kSteps[fStep].action);
				break;
			case kMsgTourActivate:
				Activate();
				break;
			default:
				BWindow::MessageReceived(message);
		}
	}

private:
	static void _SetShown(BView* view, bool shown)
	{
		if (shown && view->IsHidden(view))
			view->Show();
		else if (!shown && !view->IsHidden(view))
			view->Hide();
	}

	// -1: the welcome page
	void _ShowStep(int32 step)
	{
		fStep = step;
		bool welcome = step < 0;
		if (welcome) {
#ifdef PG_TRACKER_FEATURES
			fTitle->SetText("Telegram, the BeOS way");
			fText->SetText(APP_NAME " keeps Telegram where a BeOS keeps "
				"everything: in files with attributes. Saved files remember "
				"their chat, your chats are files Tracker can sort and "
				"query, and other applications can hand Powergram files and "
				"links.\n\nThe tour takes a minute, and can show you each "
				"part working.");
#else
			fTitle->SetText("Welcome to " APP_NAME);
			fText->SetText(APP_NAME " is a Telegram client written for Haiku "
				"and built here with Hokku, the Haiku API on Linux.\n\nThe "
				"tour shows what's new in this version.");
#endif
		} else {
			fTitle->SetText(kSteps[step].title);
			fText->SetText(kSteps[step].text);
			BString page;
			page.SetToFormat("%" B_PRId32 " of %" B_PRId32, step + 1, kStepCount);
			fPage->SetText(page);
			fNext->SetLabel(step + 1 < kStepCount ? "Next" : "Done");
			fBack->SetEnabled(step > 0);
		}
		_SetShown(fSkip, welcome);
		_SetShown(fStart, welcome);
		_SetShown(fPage, !welcome);
		_SetShown(fBack, !welcome);
		_SetShown(fNext, !welcome);
		_SetShown(fShowMe, !welcome && kSteps[step].action != kNoAction);
		SetDefaultButton(welcome ? fStart : fNext);
	}

	void _ShowMe(Action action)
	{
		BPath path;
		switch (action) {
			case kCopyQuery:
			{
				copy_text("Powergram:chat == \"*\"");
				// Tracker's Find window (Tracker's kFindButton, as Deskbar
				// asks for it)
				BMessenger tracker("application/x-vnd.Be-TRAK");
				tracker.SendMessage('Tfnd');	// Tracker's kFindButton (tracker_private.h)
				break;
			}
			case kShowHome:
				if (find_directory(B_USER_DIRECTORY, &path) == B_OK)
					show_folder(path);
				break;
			case kShowChatFiles:
				// Settings::Directory()'s, without its moving of an old
				// folder (the app did that at start)
				if (find_directory(B_USER_SETTINGS_DIRECTORY, &path) == B_OK
					&& path.Append(APP_NAME "/Chats") == B_OK)
					show_folder(path);
				break;
			case kShowSettings:
				be_app->PostMessage(kMsgShowSettings);
				break;
			case kCopyScripting:
				copy_text("hey Powergram get UnreadCount\n"
					"hey Powergram count Chat\n"
					"hey Powergram get Chat 0\n"
					"hey Powergram do Chat \"Ann Lee\"\n"
					"hey Powergram set Message of Chat \"Ann Lee\" to \"On my way\"\n"
					"hey Powergram getsuites\n");
				break;
			case kNoAction:
				break;
		}
	}

	int32			fStep;
	BStringView*	fTitle;
	BTextView*		fText;
	BCheckBox*		fDontShow;
	BStringView*	fPage;
	BButton*		fSkip;
	BButton*		fStart;
	BButton*		fBack;
	BButton*		fShowMe;
	BButton*		fNext;
};

BMessenger sTour;

}	// namespace


void
ShowTourWindow(bool dontShowAgain)
{
	// Already open: to the front.
	if (sTour.IsValid() && sTour.SendMessage(kMsgTourActivate) == B_OK)
		return;
	TourWindow* window = new TourWindow(dontShowAgain);
	sTour = BMessenger(window);
	window->Show();
}
