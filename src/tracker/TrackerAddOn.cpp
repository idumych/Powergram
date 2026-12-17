// SPDX-License-Identifier: GPL-3.0-or-later
// Tracker's Add-ons > Powergram…: hands the selected files to Powergram,
// which asks which chat they go to (or, for one file saved from a chat,
// offers to show its message). The app does the rest, as for files
// dropped on its Deskbar icon.
#include <Alert.h>
#include <Entry.h>
#include <Message.h>
#include <Roster.h>
#include <String.h>

#include <cstring>

#include "../app/Messages.h"

extern "C" void
process_refs(entry_ref /*directory*/, BMessage* message, void* /*reserved*/)
{
	if (!message->HasRef("refs"))
		return;
	message->what = B_REFS_RECEIVED;
	status_t status = be_roster->Launch(APP_SIGNATURE, message);
	if (status != B_OK && status != B_ALREADY_RUNNING) {
		BString text("Powergram could not be started: ");
		text << strerror(status);
		(new BAlert(APP_NAME, text, "OK", nullptr, nullptr, B_WIDTH_AS_USUAL,
			B_STOP_ALERT))->Go();
	}
}
