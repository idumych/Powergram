// SPDX-License-Identifier: GPL-3.0-or-later
#include "ChatList.h"

#include "ChatHistory.h"  // DecodeBase64
#include "Format.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstdlib>

namespace pp {

static std::string
FirstLine(const std::string& text)
{
	std::string out = text.substr(0, text.find('\n'));
	return out;
}


std::string
MessagePreview(const json& content)
{
	std::string type = Type(content);
	auto caption = [&](const char* label) {
		std::string text;
		text = Str(Field(content, "caption"), "text");
		return text.empty() ? std::string(label) : std::string(label) + ", " + FirstLine(text);
	};

	if (type == "messageText")
		return FirstLine(Str(Field(content, "text"), "text"));
	// A message of a single emoji comes as its own type.
	if (type == "messageAnimatedEmoji")
		return Str(content, "emoji");
	if (type == "messageDice") {
		std::string emoji = Str(content, "emoji");
		int64_t value = Int(content, "value");
		std::string text = emoji.empty() ? "\xF0\x9F\x8E\xB2" : emoji;
		return value > 0 ? text + " " + std::to_string(value) : text;
	}
	if (type == "messagePhoto")
		return caption("Photo");
	if (type == "messageVideo")
		return caption("Video");
	if (type == "messageAnimation")
		return caption("GIF");
	if (type == "messageDocument")
		return caption("Document");
	if (type == "messageAudio")
		return caption("Audio");
	if (type == "messageVoiceNote")
		return caption("Voice message");
	if (type == "messageVideoNote")
		return "Video message";
	if (type == "messageSticker") {
		std::string emoji = Str(Field(content, "sticker"), "emoji");
		return emoji.empty() ? "Sticker" : emoji + " Sticker";
	}
	if (type == "messageLocation" || type == "messageVenue")
		return "Location";
	if (type == "messageContact")
		return "Contact: " + Str(Field(content, "contact"), "first_name");
	if (type == "messagePoll")
		return "Poll: " + Str(Field(Field(content, "poll"), "question"), "text");
	if (type == "messageCall")
		return "Call";
	if (type == "messageGame")
		return "Game: " + Str(Field(content, "game"), "title");
	if (type == "messageStory")
		return "Story";
	if (type == "messageInvoice")
		return "Invoice";
	if (type == "messageChatChangeTitle")
		return "changed the group name to \"" + Str(content, "title") + "\"";
	if (type == "messageChatChangePhoto")
		return "changed the group photo";
	if (type == "messageChatDeletePhoto")
		return "removed the group photo";
	if (type == "messageChatDeleteMember")
		return "left the group";
	if (type == "messageChatJoinByLink" || type == "messageChatJoinByRequest")
		return "joined the group";
	if (type == "messageScreenshotTaken")
		return "took a screenshot";
	if (type == "messageUnsupported")
		return "This message isn't supported yet";
	if (type == "messageChatAddMembers")
		return "joined the group";
	if (type == "messageContactRegistered")
		return "joined Telegram";
	if (type == "messagePinMessage")
		return "pinned a message";
	if (type == "messageBasicGroupChatCreate" || type == "messageSupergroupChatCreate")
		return "created the group";
	return "Message";
}


std::string
Initials(const std::string& title)
{
	// Take the first UTF-8 character of the first two words.
	std::string out;
	bool atWordStart = true;
	int words = 0;
	for (size_t i = 0; i < title.size() && words < 2;) {
		unsigned char c = title[i];
		size_t len = Utf8Length(c);
		if (c == ' ') {
			atWordStart = true;
			i++;
			continue;
		}
		if (atWordStart) {
			std::string ch = title.substr(i, len);
			if (len == 1)
				ch[0] = std::toupper(c);
			out += ch;
			words++;
			atWordStart = false;
		}
		i += len;
	}
	return out;
}


std::string
ListKey(const json& chatList)
{
	std::string type = Type(chatList);
	if (type == "chatListMain")
		return "main";
	if (type == "chatListArchive")
		return "archive";
	if (type == "chatListFolder")
		return "folder:" + std::to_string(Int(chatList, "chat_folder_id"));
	return std::string();
}


void
ChatList::ApplyPositions(Chat& chat, const json& positions)
{
	if (!positions.is_array())
		return;
	for (const json& p : positions) {
		std::string key = ListKey(Field(p, "list"));
		if (key.empty())
			continue;
		Chat::Position& pos = chat.lists[key];
		pos.order = Int(p, "order");
		pos.pinned = Bool(p, "is_pinned");
		if (key == "main") {
			chat.order = pos.order;
			chat.pinned = pos.pinned;
		}
	}
}


static void
ApplyNotificationSettings(Chat& chat, const json& settings)
{
	if (!settings.is_object())
		return;
	chat.useDefaultMute = Bool(settings, "use_default_mute_for", true);
	chat.muteFor = (int32_t)Int(settings, "mute_for");
	chat.useDefaultPreview = Bool(settings, "use_default_show_preview", true);
	chat.showPreview = Bool(settings, "show_preview", true);
}


static std::string
DraftText(const json& draft)
{
	const json& content = Field(draft, "content");
	if (Type(content) != "draftMessageContentText")
		return std::string();
	return Str(Field(content, "text"), "text");
}


static void
ApplyPhoto(Chat& chat, const json& photo)
{
	chat.photoFileId = (int32_t)Int(Field(photo, "small"), "id");
	chat.photoPreview = DecodeBase64(Str(Field(photo, "minithumbnail"), "data"));
}


static Chat::Kind
KindOf(const json& type)
{
	std::string t = Type(type);
	if (t == "chatTypeBasicGroup")
		return Chat::kGroup;
	if (t == "chatTypeSupergroup")
		return Bool(type, "is_channel") ? Chat::kChannel : Chat::kGroup;
	return Chat::kPrivate;  // private and secret chats
}


// The same key as the app's: a user's id, or minus a chat's id.
static int64_t
SenderKey(const json& sender)
{
	if (Type(sender) == "messageSenderChat")
		return -Int(sender, "chat_id");
	return Int(sender, "user_id");
}


void
ChatList::ApplyLastMessage(Chat& chat, const json& message)
{
	if (!message.is_object()) {
		chat.lastText.clear();
		chat.lastSender.clear();
		chat.lastSenderKey = 0;
		chat.lastDate = 0;
		chat.outgoing = false;
		chat.outgoingRead = false;
		return;
	}
	chat.lastMessageId = Int(message, "id");
	chat.lastText = MessagePreview(Field(message, "content"));
	chat.lastDate = Int(message, "date");
	chat.outgoing = Bool(message, "is_outgoing");
	chat.lastSender = chat.outgoing ? "You" : "";
	chat.lastSenderKey = SenderKey(Field(message, "sender_id"));
	chat.outgoingRead = chat.outgoing && chat.lastMessageId <= chat.lastReadOutbox;
}


bool
ChatList::Apply(const json& object)
{
	std::string type = Type(object);

	if (type == "updateNewChat") {
		const json& c = Field(object, "chat");
		Chat chat;
		chat.id = Int(c, "id");
		if (chat.id == 0)
			return false;
		chat.title = Str(c, "title");
		const json& chatType = Field(c, "type");
		chat.kind = KindOf(chatType);
		chat.userId = Int(chatType, "user_id");
		chat.secret = Type(chatType) == "chatTypeSecret";
		chat.secretChatId = (int32_t)Int(chatType, "secret_chat_id");
		chat.autoDelete = (int32_t)Int(c, "message_auto_delete_time");
		chat.draft = DraftText(Field(c, "draft_message"));
		chat.markedUnread = Bool(c, "is_marked_as_unread");
		ApplyPhoto(chat, Field(c, "photo"));
		ApplyNotificationSettings(chat, Field(c, "notification_settings"));
		chat.unread = Int(c, "unread_count");
		chat.lastReadInbox = Int(c, "last_read_inbox_message_id");
		chat.unreadMentions = Int(c, "unread_mention_count");
		ApplyPositions(chat, Field(c, "positions"));
		chat.lastReadOutbox = Int(c, "last_read_outbox_message_id");
		ApplyLastMessage(chat, Field(c, "last_message"));
		fChats[chat.id] = chat;
		for (const auto& [key, pos] : chat.lists)
			if (pos.order != 0)
				return true;
		return false;
	}

	if (type == "updateScopeNotificationSettings") {
		std::string scope = Type(Field(object, "scope"));
		int index = scope == "notificationSettingsScopeGroupChats" ? Chat::kGroup
			: scope == "notificationSettingsScopeChannelChats" ? Chat::kChannel
			: Chat::kPrivate;
		const json& settings = Field(object, "notification_settings");
		fScopes[index].muteFor = (int32_t)Int(settings, "mute_for");
		fScopes[index].showPreview = Bool(settings, "show_preview", true);
		return false;
	}

	if (type == "updateChatFolders") {
		fFolders.clear();
		const json& folders = Field(object, "chat_folders");
		if (folders.is_array())
			for (const json& f : folders)
				fFolders.push_back({(int32_t)Int(f, "id"),
					Str(Field(Field(f, "name"), "text"), "text")});
		return true;
	}

	if (type == "updateNewMessage") {
		// Who sent each unread message, for the counts without ignored people
		const json& message = Field(object, "message");
		if (!Bool(message, "is_outgoing")) {
			std::map<int64_t, Unseen>& unseen = fUnseen[Int(message, "chat_id")];
			unseen[Int(message, "id")] = {SenderKey(Field(message, "sender_id")),
				Bool(message, "contains_unread_mention")};
			// The newest 500 a chat: a busy group nobody reads kept 2000
			// (about 130 KB) each; past 500 unread, an ignored person's
			// older messages stay in the count.
			if (unseen.size() > 500)
				unseen.erase(unseen.begin());
		}
		return false;
	}

	auto it = fChats.find(Int(object, "chat_id"));
	if (it == fChats.end())
		return false;
	Chat& chat = it->second;
	auto anyList = [](const Chat& c) {
		for (const auto& [key, pos] : c.lists)
			if (pos.order != 0)
				return true;
		return false;
	};
	bool wasVisible = anyList(chat);

	if (type == "updateChatTitle") {
		chat.title = Str(object, "title");
	} else if (type == "updateChatPosition") {
		const json& position = Field(object, "position");
		if (ListKey(Field(position, "list")).empty())
			return false;
		ApplyPositions(chat, json::array({position}));
	} else if (type == "updateChatLastMessage") {
		// No "last_message" field means the chat has none now.
		ApplyLastMessage(chat, Field(object, "last_message"));
		ApplyPositions(chat, Field(object, "positions"));
	} else if (type == "updateChatReadInbox") {
		chat.unread = Int(object, "unread_count");
		chat.lastReadInbox = Int(object, "last_read_inbox_message_id");
		_ForgetRead(chat);
	} else if (type == "updateChatReadOutbox") {
		chat.lastReadOutbox = Int(object, "last_read_outbox_message_id");
		chat.outgoingRead = chat.outgoing && chat.lastMessageId <= chat.lastReadOutbox;
	} else if (type == "updateChatIsMarkedAsUnread") {
		chat.markedUnread = Bool(object, "is_marked_as_unread");
	} else if (type == "updateChatDraftMessage") {
		chat.draft = DraftText(Field(object, "draft_message"));
		ApplyPositions(chat, Field(object, "positions"));
	} else if (type == "updateChatPhoto") {
		ApplyPhoto(chat, Field(object, "photo"));
	} else if (type == "updateChatMessageAutoDeleteTime") {
		chat.autoDelete = (int32_t)Int(object, "message_auto_delete_time");
		return false;
	} else if (type == "updateChatNotificationSettings") {
		ApplyNotificationSettings(chat, Field(object, "notification_settings"));
		return false;
	} else if (type == "updateChatUnreadMentionCount"
		|| type == "updateMessageMentionRead") {
		// The second comes when a message mentioning us was read, with
		// the count left.
		chat.unreadMentions = Int(object, "unread_mention_count");
		auto unseen = fUnseen.find(chat.id);
		if (type == "updateMessageMentionRead" && unseen != fUnseen.end()) {
			auto m = unseen->second.find(Int(object, "message_id"));
			if (m != unseen->second.end())
				m->second.mention = false;
		}
	} else
		return false;

	return wasVisible || anyList(chat);
}


std::vector<Chat>
ChatList::Sorted(const std::string& list) const
{
	std::vector<std::pair<int64_t, const Chat*>> ordered;
	for (const auto& [id, chat] : fChats) {
		auto it = chat.lists.find(list);
		if (it != chat.lists.end() && it->second.order != 0)
			ordered.push_back({it->second.order, &chat});
	}
	// Telegram's order already puts pinned chats first; ties by id keep it stable.
	std::sort(ordered.begin(), ordered.end(), [](const auto& a, const auto& b) {
		return a.first != b.first ? a.first > b.first : a.second->id > b.second->id;
	});
	std::vector<Chat> out;
	for (const auto& [order, chat] : ordered) {
		out.push_back(*chat);
		// The list's own pin state, for drawing.
		out.back().pinned = chat->lists.at(list).pinned;
	}
	return out;
}


void
ChatList::_ForgetRead(const Chat& chat)
{
	auto unseen = fUnseen.find(chat.id);
	if (unseen == fUnseen.end())
		return;
	auto& messages = unseen->second;
	messages.erase(messages.begin(), messages.upper_bound(chat.lastReadInbox));
}


int32_t
ChatList::VisibleUnread(const Chat& chat, const Hidden& hidden) const
{
	auto unseen = fUnseen.find(chat.id);
	if (!hidden || unseen == fUnseen.end())
		return chat.unread;
	int32_t count = chat.unread;
	for (auto m = unseen->second.upper_bound(chat.lastReadInbox);
			m != unseen->second.end(); ++m) {
		if (hidden(chat.id, m->second.senderKey))
			count--;
	}
	return std::max<int32_t>(count, 0);
}


int32_t
ChatList::VisibleMentions(const Chat& chat, const Hidden& hidden) const
{
	auto unseen = fUnseen.find(chat.id);
	if (!hidden || unseen == fUnseen.end())
		return chat.unreadMentions;
	int32_t count = chat.unreadMentions;
	for (const auto& [id, m] : unseen->second) {
		if (m.mention && hidden(chat.id, m.senderKey))
			count--;
	}
	return std::max<int32_t>(count, 0);
}


bool
ChatList::LastHidden(const Chat& chat, const Hidden& hidden) const
{
	return hidden && !chat.outgoing && chat.lastSenderKey != 0
		&& hidden(chat.id, chat.lastSenderKey);
}


int32_t
ChatList::UnreadChats() const
{
	return UnreadChats(nullptr);
}


int32_t
ChatList::UnreadChats(const Hidden& hidden) const
{
	int32_t count = 0;
	for (const Chat& c : Sorted("main")) {
		bool unread = VisibleUnread(c, hidden) > 0 || c.markedUnread;
		if ((unread && !IsMuted(c.id)) || VisibleMentions(c, hidden) > 0)
			count++;
	}
	return count;
}


bool
ChatList::IsMuted(int64_t chatId) const
{
	const Chat* chat = Find(chatId);
	if (chat == nullptr)
		return false;
	int32_t muteFor = chat->useDefaultMute ? fScopes[chat->kind].muteFor : chat->muteFor;
	return muteFor > 0;
}


bool
ChatList::ShowsPreview(int64_t chatId) const
{
	const Chat* chat = Find(chatId);
	if (chat == nullptr)
		return true;
	return chat->useDefaultPreview ? fScopes[chat->kind].showPreview : chat->showPreview;
}


bool
ChatList::ShouldNotify(const json& message, int64_t visibleChat, int64_t now)
{
	int64_t chatId = Int(message, "chat_id");
	if (Bool(message, "is_outgoing") || chatId == 0 || chatId == visibleChat)
		return false;
	if (Find(chatId) == nullptr)
		return false;
	if (IsMuted(chatId) && !Bool(message, "contains_unread_mention"))
		return false;
	if (now - Int(message, "date") > 300)
		return false;
	int64_t& last = fLastNotified[chatId];
	if (now - last < 3)
		return false;
	last = now;
	return true;
}


const Chat*
ChatList::Find(int64_t id) const
{
	auto it = fChats.find(id);
	return it == fChats.end() ? nullptr : &it->second;
}


json
ChatList::ListObject(const std::string& list)
{
	if (list == "archive")
		return {{"@type", "chatListArchive"}};
	if (list.rfind("folder:", 0) == 0)
		return {{"@type", "chatListFolder"}, {"chat_folder_id", std::atoi(list.c_str() + 7)}};
	return {{"@type", "chatListMain"}};
}


std::vector<json>
ChatList::MarkReadRequests(const Chat& chat)
{
	std::vector<json> out;
	if (chat.lastMessageId != 0)
		out.push_back({{"@type", "viewMessages"}, {"chat_id", chat.id},
			{"message_ids", {chat.lastMessageId}}, {"force_read", true}});
	if (chat.markedUnread)
		out.push_back({{"@type", "toggleChatIsMarkedAsUnread"}, {"chat_id", chat.id},
			{"is_marked_as_unread", false}});
	// Mentions in older messages stay unread otherwise (the "@" badge).
	if (chat.unreadMentions > 0)
		out.push_back({{"@type", "readAllChatMentions"}, {"chat_id", chat.id}});
	return out;
}


json
ChatList::MarkUnreadRequest(int64_t chatId)
{
	return {{"@type", "toggleChatIsMarkedAsUnread"}, {"chat_id", chatId},
		{"is_marked_as_unread", true}};
}


json
ChatList::MuteRequest(int64_t chatId, bool mute)
{
	return {{"@type", "setChatNotificationSettings"}, {"chat_id", chatId},
		{"notification_settings", {{"@type", "chatNotificationSettings"},
			{"use_default_mute_for", !mute}, {"mute_for", mute ? 366 * 86400 : 0},
			{"use_default_sound", true}, {"use_default_show_preview", true},
			{"use_default_mute_stories", true}, {"use_default_story_sound", true},
			{"use_default_show_story_poster", true},
			{"use_default_disable_pinned_message_notifications", true},
			{"use_default_disable_mention_notifications", true}}}};
}


json
ChatList::PinRequest(int64_t chatId, const std::string& list, bool pin)
{
	return {{"@type", "toggleChatIsPinned"}, {"chat_list", ListObject(list)},
		{"chat_id", chatId}, {"is_pinned", pin}};
}


json
ChatList::MoveRequest(int64_t chatId, const std::string& toList)
{
	return {{"@type", "addChatToList"}, {"chat_id", chatId}, {"chat_list", ListObject(toList)}};
}


std::vector<json>
ChatList::DeleteRequests(const Chat& chat)
{
	json deleteHistory = {{"@type", "deleteChatHistory"}, {"chat_id", chat.id},
		{"remove_from_chat_list", true}, {"revoke", false}};
	if (chat.secret)
		return {{{"@type", "closeSecretChat"}, {"secret_chat_id", chat.secretChatId}},
			deleteHistory};
	if (chat.kind == Chat::kPrivate)
		return {deleteHistory};
	return {{{"@type", "leaveChat"}, {"chat_id", chat.id}}, deleteHistory};
}


json
ChatList::DraftRequest(int64_t chatId, const std::string& text)
{
	json request = {{"@type", "setChatDraftMessage"}, {"chat_id", chatId}};
	if (!text.empty())
		request["draft_message"] = {{"@type", "draftMessage"},
			{"content", {{"@type", "draftMessageContentText"},
				{"text", {{"@type", "formattedText"}, {"text", text}}}}}};
	return request;
}


json
ChatList::LoadRequest(int limit, const std::string& list)
{
	return {{"@type", "loadChats"}, {"chat_list", ListObject(list)},
		{"limit", limit}, {"@extra", "loadChats"}};
}

} // namespace pp
