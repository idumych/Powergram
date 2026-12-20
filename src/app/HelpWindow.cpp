// SPDX-License-Identifier: GPL-3.0-or-later
#include "HelpWindow.h"

#include <Font.h>
#include <LayoutBuilder.h>
#include <Messenger.h>
#include <ScrollView.h>
#include <TextView.h>
#include <Window.h>

#include <string.h>

#include "Messages.h"

#ifdef PG_TRACKER_FEATURES

namespace {

const uint32 kMsgHelpActivate = 'hlpa';

enum Style { kBody, kHeading, kTitle, kCode };

struct Part {
	Style		style;
	const char*	text;
};

// The README's "Files, Tracker and scripting", shorter.
const Part kParts[] = {
	{ kTitle, PG_HELP_TITLE "\n" },
	{ kBody, "Powergram uses what Haiku inherited from BeOS: attributes on "
		"files, queries, Tracker"
#ifdef PG_HAIKU_FEATURES
		", replicants and scripting"
#endif
		".\n" },

#ifdef PG_HAIKU_FEATURES
	{ kHeading, "\nSaved files remember where they came from\n" },
	{ kBody, "A file saved from a chat (Save as… or dragged out) gets "
		"attributes: Powergram:chat, Powergram:from, Powergram:text (the "
		"caption) and Powergram:when. The chat and the sender are indexed, "
		"so queries find them. In Tracker's Find window (Alt+F), choose "
		"\"by formula\" and type:\n" },
	{ kCode, "    Powergram:from == \"Ann*\"\n" },
	{ kBody, "or in Terminal:\n" },
	{ kCode, "    query 'Powergram:chat == \"Haiku app makers\"'\n"
		"    listattr -l FILE\n" },
	{ kBody, "To go back to the message, open the file with Powergram "
		"(right-click it, Add-ons > Powergram…). A message whose file "
		"you saved has Show in Tracker in its menu, which finds the copy "
		"even after it was moved or renamed.\n" },
#endif

	{ kHeading, "\nDragging things out of a chat\n" },
	{ kBody, "Photos, videos and files: drag one to a Tracker window or the "
		"Desktop to save it there. Text: select some, then drag the "
		"selection; Tracker makes a text file of it, other applications take "
		"it as text. People: drag the picture in a private chat's Info "
		"window (Alt+I) to Tracker to make a People file.\n" },

#ifdef PG_HAIKU_FEATURES
	{ kHeading, "\nSending files from Tracker\n" },
	{ kBody, "Select files in Tracker, right-click, and choose Add-ons > "
		"Powergram…: Powergram asks which chat they go to, and starts "
		"if it isn't running. Files dropped on its Deskbar icon go the same "
		"way.\n" },
#endif

	{ kHeading, "\nYour chats as files\n" },
	{ kBody, "Each chat of your main list is a small file in "
		"~/config/settings/Powergram/Chats, with its unread count, last "
		"message and its time as attributes. In Tracker, Attributes > "
		"Telegram chat shows them as columns; double-click a file to open "
		"the chat. A query keeps listing the chats with something unread:\n" },
	{ kCode, "    Powergram:unread > 0\n" },
	{ kBody, "The last message is left out for secret chats, people you "
		"ignore, and when Settings > \"Show the message text in "
		"notifications\" is off.\n" },

#ifdef PG_HAIKU_FEATURES
	{ kHeading, "\nA Desktop replicant\n" },
	{ kBody, "Settings shows the Deskbar icon with a small handle at its "
		"lower left. Drag the handle to the Desktop: the unread count stays "
		"there, also after Powergram quits. Right-click the handle to "
		"remove it. Handles show while Deskbar's \"Show replicants\" is "
		"on.\n" },
#endif

	{ kHeading, "\nTelegram links from other applications\n" },
	{ kBody, "tg: links (such as tg://resolve?domain=haiku) clicked in a "
		"browser, a mail or a document open in Powergram, unless FileTypes "
		"gives application/x-vnd.Be.URL.tg to another application. t.me "
		"links still open in your browser.\n" },

#ifdef PG_HAIKU_FEATURES
	{ kHeading, "\nScripting with hey\n" },
	{ kBody, "While Powergram runs, hey and other scripts can use it:\n" },
	{ kCode, "    hey Powergram get UnreadCount\n"
		"    hey Powergram count Chat\n"
		"    hey Powergram get Chat 0\n"
		"    hey Powergram do Chat \"Ann Lee\"\n"
		"    hey Powergram set Message of Chat \"Ann Lee\" to \"On my way\"\n"
		"    hey Powergram getsuites\n" },
	{ kBody, "Chat names ignore case. Logged out, the chat commands answer "
		"\"Powergram is not logged in.\"\n" },
#else
	{ kHeading, "\nNot on VitruvianOS yet\n" },
	{ kBody, "Queries on saved files, the Tracker add-on, the Desktop "
		"replicant and scripting with hey are for Haiku and Renku OS.\n" },
#endif
};


class HelpWindow : public BWindow {
public:
	HelpWindow()
		:
		BWindow(BRect(0, 0, 520, 560), PG_HELP_TITLE, B_TITLED_WINDOW,
			B_AUTO_UPDATE_SIZE_LIMITS | B_CLOSE_ON_ESCAPE)
	{
		BTextView* text = new BTextView("help");
		text->SetStylable(true);
		text->SetWordWrap(true);
		text->MakeEditable(false);
		text->SetViewUIColor(B_DOCUMENT_BACKGROUND_COLOR);
		text->SetInsets(12, 10, 12, 10);
		text->SetExplicitMinSize(BSize(be_plain_font->StringWidth("m") * 24,
			be_plain_font->Size() * 10));

		rgb_color color = ui_color(B_DOCUMENT_TEXT_COLOR);
		for (const Part& part : kParts) {
			BFont font(be_plain_font);
			switch (part.style) {
				case kTitle:
					font = *be_bold_font;
					font.SetSize(font.Size() * 1.5f);
					break;
				case kHeading:
					font = *be_bold_font;
					font.SetSize(font.Size() * 1.15f);
					break;
				case kCode:
					font = *be_fixed_font;
					break;
				case kBody:
					break;
			}
			text_run_array runs;
			runs.count = 1;
			runs.runs[0].offset = 0;
			runs.runs[0].font = font;
			runs.runs[0].color = color;
			text->Insert(text->TextLength(), part.text, strlen(part.text), &runs);
		}
		text->Select(0, 0);
		text->ScrollToOffset(0);

		BScrollView* scroll = new BScrollView("help scroll", text, 0, false,
			true, B_NO_BORDER);
		BLayoutBuilder::Group<>(this, B_VERTICAL, 0)
			.Add(scroll);
		CenterOnScreen();
	}

	void MessageReceived(BMessage* message) override
	{
		if (message->what == kMsgHelpActivate)
			Activate();
		else
			BWindow::MessageReceived(message);
	}
};

BMessenger sHelp;

}	// namespace


void
ShowHelpWindow()
{
	// Already open: to the front.
	if (sHelp.IsValid() && sHelp.SendMessage(kMsgHelpActivate) == B_OK)
		return;
	HelpWindow* window = new HelpWindow();
	sHelp = BMessenger(window);
	window->Show();
}

#else	// Linux: the menu has no help item

void
ShowHelpWindow()
{
}

#endif
