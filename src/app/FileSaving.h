// SPDX-License-Identifier: GPL-3.0-or-later
// Received files on disk: giving TDLib's downloads a file type so the
// right application opens them, and copying them where the user saves them,
// with attributes saying where they came from.
#pragma once

#include <Entry.h>
#include <Message.h>
#include <SupportDefs.h>

#include <string>

// Sniffs the file's type; if that finds nothing better than a plain file,
// uses `mimeType` (what the sender's app said), when there is one.
void GiveFileType(const char* path, const std::string& mimeType);

// Where a saved file came from, as attributes (Powergram:chat, :from,
// :text, :when, :chat_id, :message_id), indexed so Tracker's Find can query
// them ("everything Ann sent"); opening the file with Powergram goes back to
// the message.
struct FileOrigin {
	int64 chatId = 0;
	int64 messageId = 0;
	std::string chat;     // the chat's name
	std::string sender;
	std::string text;     // the caption
	int64 date = 0;       // unix time
};
void WriteOrigin(const char* path, const FileOrigin& origin);
// False if the file has no origin attributes.
bool ReadOrigin(const char* path, FileOrigin* origin);
// A copy of a message's file saved earlier, wherever it was moved since:
// found by a query for its origin attributes. False if none is found (or
// the volumes can't be queried).
bool FindSavedCopy(int64 chatId, int64 messageId, entry_ref* ref);
// Opens a Tracker window on the file's folder with the file selected.
void ShowInTracker(const entry_ref& ref);

// Text from a message saved as a plain text file, with its origin.
status_t WriteTextFile(const char* path, const std::string& text, const FileOrigin& origin);

// Copies `from` to `to` (replacing it) and gives the copy its type. With
// `wait` false it runs in a thread of its own, as documents can be big, and
// tells the user if it fails; with `wait` true it returns the result.
status_t SaveCopy(const std::string& from, const std::string& to,
	const std::string& mimeType, bool wait = false,
	const FileOrigin& origin = FileOrigin());

// Whether `name` stays in the folder it's appended to: not empty, no "/",
// not "." or "..". File names come from senders, so they are checked
// wherever one is written.
bool IsPlainFileName(const char* name);

// Dragging a file out to Tracker before it exists: the drag message offers
// one (B_COPY_TARGET), Tracker makes an empty file where it's dropped and
// replies with where; DropTarget reads that reply (false if it isn't one).
BMessage FileDragMessage(const char* name, const char* mimeType);
bool DropTarget(const BMessage* reply, entry_ref* directory, BString* name);

// A People file (application/x-person) for someone, as the People app and
// contact queries read it: META:name, META:nickname, META:hphone, META:url.
// Empty values are left out.
status_t WritePeopleFile(const char* path, const std::string& name,
	const std::string& nickname, const std::string& phone, const std::string& url);
