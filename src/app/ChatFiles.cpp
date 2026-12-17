// SPDX-License-Identifier: GPL-3.0-or-later
#include "ChatFiles.h"

#include <Directory.h>
#include <File.h>
#include <fs_index.h>
#include <InterfaceDefs.h>
#include <Mime.h>
#include <NodeInfo.h>
#include <String.h>

#include <cstdio>
#include <cstring>
#include <sys/stat.h>
#include <ctime>
#include <set>

#include "FileSaving.h"
#include "Messages.h"

static const char* kChatIdAttr = "Powergram:chat_id";
static const char* kUnreadAttr = "Powergram:unread";
static const char* kLastAttr = "Powergram:last";
static const char* kWhenAttr = "Powergram:when";


void
ChatFiles::SetFolder(const BPath& folder)
{
	fFolder = folder;
	create_directory(folder.Path(), 0700);
	struct stat st;   // the volume (V\OS's node_ref has no device field)
	if (BDirectory(folder.Path()).GetStat(&st) == B_OK)
		fs_create_index(st.st_dev, kUnreadAttr, B_INT32_TYPE, 0);
	Clear();
}


void
ChatFiles::Update(const std::vector<ChatFile>& chats)
{
	if (fFolder.InitCheck() != B_OK)
		return;
	// Chats that left the list (archived, left, deleted) lose their file,
	// or queries would keep finding them.
	std::set<int64> listed;
	for (const ChatFile& chat : chats)
		listed.insert(chat.id);
	for (auto it = fNames.begin(); it != fNames.end();) {
		if (listed.count(it->first) == 0) {
			BEntry(BPath(fFolder.Path(), it->second.c_str()).Path()).Remove();
			fWritten.erase(it->first);
			it = fNames.erase(it);
		} else
			++it;
	}
	for (const ChatFile& chat : chats) {
		auto written = fWritten.find(chat.id);
		if (written != fWritten.end() && written->second == chat)
			continue;
		// The chat's name, unless another chat has it already.
		// Short enough for a file name (255 bytes) with " (id)" added.
		BString leaf(chat.title.c_str());
		leaf.ReplaceAll('/', '-');
		leaf.TruncateChars(50);
		if (!IsPlainFileName(leaf.String()))
			leaf = "Chat";
		for (const auto& other : fNames) {
			if (other.first != chat.id && other.second == leaf.String()) {
				leaf << " (" << chat.id << ")";
				break;
			}
		}
		BPath path(fFolder.Path(), leaf.String());
		auto old = fNames.find(chat.id);
		if (old != fNames.end() && old->second != leaf.String())
			rename(BPath(fFolder.Path(), old->second.c_str()).Path(), path.Path());

		BFile file(path.Path(), B_WRITE_ONLY | B_CREATE_FILE);
		if (file.InitCheck() != B_OK)
			continue;
		if (old == fNames.end())
			BNodeInfo(&file).SetType(kChatFileType);
		file.WriteAttr(kChatIdAttr, B_INT64_TYPE, 0, &chat.id, sizeof(chat.id));
		file.WriteAttr(kUnreadAttr, B_INT32_TYPE, 0, &chat.unread, sizeof(chat.unread));
		time_t when = (time_t)chat.date;
		file.WriteAttr(kWhenAttr, B_TIME_TYPE, 0, &when, sizeof(when));
		BString last(chat.last.c_str());
		if (last.IsEmpty())
			file.RemoveAttr(kLastAttr);
		else
			file.WriteAttrString(kLastAttr, &last);
		fWritten[chat.id] = chat;
		fNames[chat.id] = leaf.String();
	}
}


void
ChatFiles::Clear()
{
	fWritten.clear();
	fNames.clear();
	BDirectory folder(fFolder.Path());
	BEntry entry;
	while (folder.GetNextEntry(&entry) == B_OK)
		entry.Remove();
}


void
ChatFiles::InstallType()
{
	BMimeType type(kChatFileType);
	if (!type.IsInstalled())
		type.Install();
	type.SetShortDescription("Telegram chat");
	BMessage attrs;
	const struct { const char* name; const char* label; type_code type; int32 width; } kAttrs[] = {
		{kUnreadAttr, "Unread", B_INT32_TYPE, 60},
		{kLastAttr, "Last message", B_STRING_TYPE, 250},
		{kWhenAttr, "Last message at", B_TIME_TYPE, 140}};
	for (const auto& a : kAttrs) {
		attrs.AddString("attr:name", a.name);
		attrs.AddString("attr:public_name", a.label);
		attrs.AddInt32("attr:type", a.type);
		attrs.AddBool("attr:viewable", true);
		attrs.AddBool("attr:editable", false);
		attrs.AddInt32("attr:width", a.width);
		attrs.AddInt32("attr:alignment", a.type == B_INT32_TYPE ? B_ALIGN_RIGHT : B_ALIGN_LEFT);
		attrs.AddBool("attr:extra", false);
	}
	type.SetAttrInfo(&attrs);
	char app[B_MIME_TYPE_LENGTH];
	if (type.GetPreferredApp(app) != B_OK)
		type.SetPreferredApp(APP_SIGNATURE);
}


int64
ChatFiles::ChatOf(const entry_ref& ref)
{
	BNode node(&ref);
	char type[B_MIME_TYPE_LENGTH] = "";
	int64 id = 0;
	if (BNodeInfo(&node).GetType(type) != B_OK || strcmp(type, kChatFileType) != 0
		|| node.ReadAttr(kChatIdAttr, B_INT64_TYPE, 0, &id, sizeof(id)) != sizeof(id))
		return 0;
	return id;
}
