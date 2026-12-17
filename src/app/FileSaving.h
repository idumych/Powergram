// SPDX-License-Identifier: GPL-3.0-or-later
// Received files on disk: giving TDLib's downloads a file type so the
// right application opens them, and copying them where the user saves them,
// with attributes saying where they came from.
#pragma once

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

// Copies `from` to `to` (replacing it) and gives the copy its type. With
// `wait` false it runs in a thread of its own, as documents can be big, and
// tells the user if it fails; with `wait` true it returns the result.
status_t SaveCopy(const std::string& from, const std::string& to,
	const std::string& mimeType, bool wait = false,
	const FileOrigin& origin = FileOrigin());
