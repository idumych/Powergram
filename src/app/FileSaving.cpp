// SPDX-License-Identifier: GPL-3.0-or-later
#include "FileSaving.h"

#include <Alert.h>
#include <File.h>
#include <fs_index.h>
#include <Mime.h>
#include <Messenger.h>
#include <NodeInfo.h>
#include <Path.h>
#include <Query.h>
#include <String.h>
#include <Volume.h>
#include <VolumeRoster.h>

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <sys/stat.h>
#include <ctime>
#include <strings.h>
#include <unistd.h>
#include <thread>
#include <vector>

#include "Messages.h"

void
GiveFileType(const char* path, const std::string& mimeType)
{
	update_mime_info(path, false, true, B_UPDATE_MIME_INFO_NO_FORCE);
	BNode node(path);
	BNodeInfo info(&node);
	char type[B_MIME_TYPE_LENGTH] = "";
	if (!mimeType.empty() && (info.GetType(type) != B_OK
			|| strcmp(type, B_FILE_MIME_TYPE) == 0))
		info.SetType(mimeType.c_str());
}


static const char* kChatAttr = "Powergram:chat";
static const char* kFromAttr = "Powergram:from";
static const char* kTextAttr = "Powergram:text";
static const char* kWhenAttr = "Powergram:when";
static const char* kChatIdAttr = "Powergram:chat_id";
static const char* kMessageIdAttr = "Powergram:message_id";


void
WriteOrigin(const char* path, const FileOrigin& origin)
{
	BNode node(path);
	if (node.InitCheck() != B_OK || origin.chatId == 0)
		return;
	// The names Find queries by; fails harmlessly if there already, or on
	// a volume without indexes. The volume from stat: V\OS's node_ref has
	// no device field.
	struct stat st;
	if (node.GetStat(&st) == B_OK) {
		fs_create_index(st.st_dev, kChatAttr, B_STRING_TYPE, 0);
		fs_create_index(st.st_dev, kFromAttr, B_STRING_TYPE, 0);
		fs_create_index(st.st_dev, kMessageIdAttr, B_INT64_TYPE, 0);
	}
	BString chat(origin.chat.c_str()), from(origin.sender.c_str()),
		text(origin.text.c_str());
	node.WriteAttrString(kChatAttr, &chat);
	if (!from.IsEmpty())
		node.WriteAttrString(kFromAttr, &from);
	if (!text.IsEmpty())
		node.WriteAttrString(kTextAttr, &text);
	time_t when = (time_t)origin.date;
	node.WriteAttr(kWhenAttr, B_TIME_TYPE, 0, &when, sizeof(when));
	node.WriteAttr(kChatIdAttr, B_INT64_TYPE, 0, &origin.chatId, sizeof(int64));
	node.WriteAttr(kMessageIdAttr, B_INT64_TYPE, 0, &origin.messageId, sizeof(int64));
}


bool
ReadOrigin(const char* path, FileOrigin* origin)
{
	BNode node(path);
	FileOrigin o;
	if (node.ReadAttr(kChatIdAttr, B_INT64_TYPE, 0, &o.chatId, sizeof(int64))
			!= (ssize_t)sizeof(int64)
		|| node.ReadAttr(kMessageIdAttr, B_INT64_TYPE, 0, &o.messageId, sizeof(int64))
			!= (ssize_t)sizeof(int64)
		|| o.chatId == 0)
		return false;
	BString value;
	if (node.ReadAttrString(kChatAttr, &value) == B_OK)
		o.chat = value.String();
	if (node.ReadAttrString(kFromAttr, &value) == B_OK)
		o.sender = value.String();
	if (node.ReadAttrString(kTextAttr, &value) == B_OK)
		o.text = value.String();
	time_t when = 0;
	if (node.ReadAttr(kWhenAttr, B_TIME_TYPE, 0, &when, sizeof(when)) == (ssize_t)sizeof(when))
		o.date = when;
	*origin = o;
	return true;
}


bool
FindSavedCopy(int64 chatId, int64 messageId, entry_ref* ref)
{
	BString predicate;
	predicate << kMessageIdAttr << " == " << messageId;
	BVolumeRoster volumes;
	BVolume volume;
	while (volumes.GetNextVolume(&volume) == B_OK) {
		if (!volume.KnowsQuery())
			continue;
		BQuery query;
		query.SetVolume(&volume);
		query.SetPredicate(predicate.String());
		if (query.Fetch() != B_OK)
			continue;
		// Message ids repeat across chats: the chat must match too.
		while (query.GetNextRef(ref) == B_OK) {
			FileOrigin origin;
			if (ReadOrigin(BPath(ref).Path(), &origin) && origin.chatId == chatId)
				return true;
		}
	}
	return false;
}


void
ShowInTracker(const entry_ref& ref)
{
	BEntry parent;
	entry_ref folder;
	if (BEntry(&ref).GetParent(&parent) != B_OK || parent.GetRef(&folder) != B_OK)
		return;
	BMessenger tracker("application/x-vnd.Be-TRAK");
	BMessage open(B_REFS_RECEIVED);
	open.AddRef("refs", &folder);
	tracker.SendMessage(&open);
	BMessage select('Tsel');   // Tracker's kSelect (tracker_private.h)
	select.AddRef("refs", &ref);
	tracker.SendMessage(&select);
}


status_t
WriteTextFile(const char* path, const std::string& text, const FileOrigin& origin)
{
	BFile file(path, B_WRITE_ONLY | B_CREATE_FILE | B_ERASE_FILE);
	status_t status = file.InitCheck();
	if (status == B_OK && file.Write(text.data(), text.size()) != (ssize_t)text.size())
		status = B_IO_ERROR;
	if (status != B_OK)
		return status;
	BNodeInfo(&file).SetType("text/plain");
	file.Unset();
	WriteOrigin(path, origin);
	return B_OK;
}


// Written beside the destination, then renamed over it: a full disk or
// quitting mid-copy leaves a file the user chose to replace as it was.
static status_t
Copy(const std::string& from, const std::string& to, const std::string& mimeType,
	const FileOrigin& origin)
{
	const std::string part = to + ".part";
	BFile in(from.c_str(), B_READ_ONLY);
	BFile out(part.c_str(), B_WRITE_ONLY | B_CREATE_FILE | B_ERASE_FILE);
	status_t status = in.InitCheck() != B_OK ? in.InitCheck() : out.InitCheck();
	std::vector<char> buffer(256 * 1024);
	while (status == B_OK) {
		ssize_t got = in.Read(buffer.data(), buffer.size());
		if (got < 0)
			status = (status_t)got;
		if (got <= 0)
			break;
		ssize_t put = out.Write(buffer.data(), got);
		if (put != got)
			status = put < 0 ? (status_t)put : B_IO_ERROR;
	}
	if (status == B_OK)
		status = out.Sync();
	out.Unset();
	if (status == B_OK && rename(part.c_str(), to.c_str()) != 0)
		status = errno;
	if (status != B_OK) {
		unlink(part.c_str());
		return status;
	}
	GiveFileType(to.c_str(), mimeType);
	WriteOrigin(to.c_str(), origin);
	return B_OK;
}


status_t
SaveCopy(const std::string& from, const std::string& to, const std::string& mimeType,
	bool wait, const FileOrigin& origin)
{
	if (wait)
		return Copy(from, to, mimeType, origin);
	std::thread([from, to, mimeType, origin]() {
		status_t status = Copy(from, to, mimeType, origin);
		if (status != B_OK) {
			BString text("Could not save the file: ");
			text << strerror(status);
			(new BAlert(APP_NAME, text, "OK", nullptr, nullptr, B_WIDTH_AS_USUAL,
				B_WARNING_ALERT))->Go(nullptr);
		}
	}).detach();
	return B_OK;
}


bool
IsPlainFileName(const char* name)
{
	return name != nullptr && name[0] != '\0' && strchr(name, '/') == nullptr
		&& strcmp(name, ".") != 0 && strcmp(name, "..") != 0;
}


BMessage
FileDragMessage(const char* name, const char* mimeType)
{
	BMessage drag(B_SIMPLE_DATA);
	drag.AddInt32("be:actions", B_COPY_TARGET);
	drag.AddString("be:types", B_FILE_MIME_TYPE);
	drag.AddString("be:filetypes", mimeType);
	drag.AddString("be:clip_name", name);
	return drag;
}


bool
DropTarget(const BMessage* reply, entry_ref* directory, BString* name)
{
	const char* type;
	return reply->what == B_COPY_TARGET
		&& reply->FindString("be:types", &type) == B_OK
		&& strcasecmp(type, B_FILE_MIME_TYPE) == 0
		&& reply->FindRef("directory", directory) == B_OK
		&& reply->FindString("name", name) == B_OK;
}


status_t
WritePeopleFile(const char* path, const std::string& name, const std::string& nickname,
	const std::string& phone, const std::string& url)
{
	BFile file(path, B_WRITE_ONLY | B_CREATE_FILE);
	if (file.InitCheck() != B_OK)
		return file.InitCheck();
	BNodeInfo(&file).SetType("application/x-person");
	const std::pair<const char*, const std::string*> attrs[] = {{"META:name", &name},
		{"META:nickname", &nickname}, {"META:hphone", &phone}, {"META:url", &url}};
	for (const auto& attr : attrs) {
		if (attr.second->empty())
			continue;
		BString value(attr.second->c_str());
		status_t status = file.WriteAttrString(attr.first, &value);
		if (status != B_OK)
			return status;
	}
	return B_OK;
}
