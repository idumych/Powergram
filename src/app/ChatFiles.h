// SPDX-License-Identifier: GPL-3.0-or-later
// The chats of the main list as files, one each, the way BeMail keeps mail:
// their attributes (Powergram:unread, :last, :when, :chat_id) show as
// Tracker columns and answer queries ("Powergram:unread > 0" finds the chats
// with something unread), and opening one opens the chat in Powergram.
#pragma once

#include <Entry.h>
#include <Path.h>

#include <map>
#include <string>
#include <vector>

#define kChatFileType "application/x-vnd.powergram-chat"

struct ChatFile {
	int64 id = 0;
	std::string title;
	int32 unread = 0;
	std::string last;   // the last message; empty keeps it off the disk
	int64 date = 0;     // unix time

	bool operator==(const ChatFile& o) const
	{
		return id == o.id && title == o.title && unread == o.unread && last == o.last
			&& date == o.date;
	}
};

class ChatFiles {
public:
	// Starts afresh in `folder` (made if needed); until then nothing is
	// written (Linux, where nothing would read them).
	void SetFolder(const BPath& folder);
	// Writes the chats whose file isn't up to date.
	void Update(const std::vector<ChatFile>& chats);
	// Removes them all (logging out, or starting afresh).
	void Clear();

	// The file type, with the attributes Tracker shows as columns, opened
	// by Powergram unless the user chose another app.
	static void InstallType();
	// The chat a chat file stands for; 0 if `ref` isn't one.
	static int64 ChatOf(const entry_ref& ref);

private:
	BPath fFolder;
	std::map<int64, ChatFile> fWritten;
	std::map<int64, std::string> fNames;   // each chat's file name
};
