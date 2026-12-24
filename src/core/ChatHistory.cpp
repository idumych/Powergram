// SPDX-License-Identifier: GPL-3.0-or-later
#include "ChatHistory.h"

#include "ChatList.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>

namespace pp {

std::string
DecodeBase64(const std::string& text)
{
	static const std::string chars =
		"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
	std::string out;
	int bits = 0;
	unsigned int value = 0;
	for (char c : text) {
		size_t index = chars.find(c);
		if (c == '-' ) index = 62;  // URL-safe variants
		if (c == '_') index = 63;
		if (index == std::string::npos)
			continue;  // padding, whitespace
		value = (value << 6) | (unsigned int)index;
		bits += 6;
		if (bits >= 8) {
			bits -= 8;
			out += (char)((value >> bits) & 0xff);
		}
	}
	return out;
}


// How big a file is, or how big TDLib expects it to be.
int64_t
FileSize(const json& file)
{
	int64_t size = Int(file, "size");
	return size != 0 ? size : Int(file, "expected_size");
}


Media
PhotoMedia(const json& photo, int maxSide)
{
	Media media;
	media.kind = Media::kPhoto;
	const json& mini = Field(photo, "minithumbnail");
	media.minithumbnail = DecodeBase64(Str(mini, "data"));
	media.width = (int32_t)Int(mini, "width");
	media.height = (int32_t)Int(mini, "height");

	const json& sizes = Field(photo, "sizes");
	if (!sizes.is_array())
		return media;
	const json* best = nullptr;
	const json* largest = nullptr;
	auto side = [](const json& s) { return std::max(Int(s, "width"), Int(s, "height")); };
	for (const json& size : sizes) {
		if (!Field(size, "photo").is_object())
			continue;
		if (largest == nullptr || side(size) > side(*largest))
			largest = &size;
		if (side(size) >= maxSide && (best == nullptr || side(size) < side(*best)))
			best = &size;
	}
	if (best == nullptr)
		best = largest;
	if (best != nullptr) {
		media.fileId = (int32_t)Int(Field(*best, "photo"), "id");
		media.width = (int32_t)Int(*best, "width");
		media.height = (int32_t)Int(*best, "height");
	}
	if (largest != nullptr) {
		media.fullFileId = (int32_t)Int(Field(*largest, "photo"), "id");
		media.fileSize = FileSize(Field(*largest, "photo"));
	}
	return media;
}


Media
StickerMedia(const json& sticker)
{
	Media media;
	media.kind = Media::kSticker;
	media.emoji = Str(sticker, "emoji");
	media.width = (int32_t)Int(sticker, "width");
	media.height = (int32_t)Int(sticker, "height");
	// Haiku decodes WebP; Lottie (.tgs) and video (.webm) stickers play,
	// and show their still thumbnail meanwhile when it's an image format,
	// else the emoji.
	std::string stickerFormat = Type(Field(sticker, "format"));
	if (stickerFormat == "stickerFormatWebp") {
		media.fileId = (int32_t)Int(Field(sticker, "sticker"), "id");
		return media;
	}
	if (stickerFormat == "stickerFormatTgs" || stickerFormat == "stickerFormatWebm") {
		media.animationFileId = (int32_t)Int(Field(sticker, "sticker"), "id");
		media.animationFormat = stickerFormat == "stickerFormatTgs" ? Media::kTgs : Media::kWebm;
	}
	const json& thumbnail = Field(sticker, "thumbnail");
	std::string format = Type(Field(thumbnail, "format"));
	if (format == "thumbnailFormatWebp" || format == "thumbnailFormatJpeg"
		|| format == "thumbnailFormatPng" || format == "thumbnailFormatGif") {
		media.fileId = (int32_t)Int(Field(thumbnail, "file"), "id");
		if (media.width == 0) {
			media.width = (int32_t)Int(thumbnail, "width");
			media.height = (int32_t)Int(thumbnail, "height");
		}
	}
	return media;
}


Media
VideoMedia(const json& video, Media::Kind kind, const char* fileField)
{
	Media media;
	media.kind = kind;
	const json& mini = Field(video, "minithumbnail");
	media.minithumbnail = DecodeBase64(Str(mini, "data"));
	media.duration = (int32_t)Int(video, "duration");
	media.width = (int32_t)Int(video, "width");
	media.height = (int32_t)Int(video, "height");
	if (kind == Media::kVideoNote)
		media.width = media.height = (int32_t)Int(video, "length");
	const json& thumbnail = Field(video, "thumbnail");
	std::string format = Type(Field(thumbnail, "format"));
	if (format == "thumbnailFormatJpeg" || format == "thumbnailFormatPng"
		|| format == "thumbnailFormatWebp" || format == "thumbnailFormatGif") {
		media.fileId = (int32_t)Int(Field(thumbnail, "file"), "id");
		if (media.width == 0) {
			media.width = (int32_t)Int(thumbnail, "width");
			media.height = (int32_t)Int(thumbnail, "height");
		}
	}
	if (media.width == 0) {
		media.width = (int32_t)Int(mini, "width");
		media.height = (int32_t)Int(mini, "height");
	}
	media.fullFileId = (int32_t)Int(Field(video, fileField), "id");
	media.fileSize = FileSize(Field(video, fileField));
	if (kind == Media::kAnimation) {
		media.animationFileId = media.fullFileId;
		media.animationFormat = Media::kMp4;
	}
	return media;
}


std::string
UnpackWaveform(const std::string& packed)
{
	std::string levels;
	size_t count = packed.size() * 8 / 5;
	for (size_t i = 0; i < count; i++) {
		size_t bit = i * 5;
		unsigned value = (unsigned char)packed[bit / 8];
		if (bit / 8 + 1 < packed.size())
			value |= (unsigned)(unsigned char)packed[bit / 8 + 1] << 8;
		levels += (char)((value >> (bit % 8)) & 31);
	}
	return levels;
}


Media
VoiceMedia(const json& voiceNote)
{
	Media media;
	media.kind = Media::kVoice;
	media.duration = (int32_t)Int(voiceNote, "duration");
	// TDLib's JSON gives bytes as base64.
	media.waveform = UnpackWaveform(DecodeBase64(Str(voiceNote, "waveform")));
	media.fullFileId = (int32_t)Int(Field(voiceNote, "voice"), "id");
	media.fileSize = FileSize(Field(voiceNote, "voice"));
	return media;
}


bool
ViewsInApp(Media::Kind kind)
{
	return kind == Media::kPhoto || kind == Media::kVideo || kind == Media::kAnimation
		|| kind == Media::kVideoNote;
}


std::string
PlayerTime(double seconds)
{
	long total = seconds > 0 ? (long)seconds : 0;
	char text[32];
	if (total >= 3600)
		snprintf(text, sizeof(text), "%ld:%02ld:%02ld", total / 3600, total / 60 % 60,
			total % 60);
	else
		snprintf(text, sizeof(text), "%ld:%02ld", total / 60, total % 60);
	return text;
}


bool
IsPlayableVideo(const std::string& mimeType, const std::string& path)
{
	if (mimeType == "video/mp4" || mimeType == "video/quicktime" || mimeType == "video/x-m4v")
		return true;
	std::string name = path;
	for (char& c : name)
		c = (char)std::tolower((unsigned char)c);
	for (const char* extension : {".mp4", ".m4v", ".mov"}) {
		size_t n = strlen(extension);
		if (name.size() > n && name.compare(name.size() - n, n, extension) == 0)
			return true;
	}
	return false;
}


bool
IsGif(const std::string& mimeType, const std::string& path)
{
	if (mimeType == "image/gif")
		return true;
	std::string name = path;
	for (char& c : name)
		c = (char)std::tolower((unsigned char)c);
	return name.size() > 4 && name.compare(name.size() - 4, 4, ".gif") == 0;
}


bool
IsHaikuIcon(const json& document)
{
	std::string name = Str(document, "file_name");
	for (char& c : name)
		c = (char)std::tolower((unsigned char)c);
	std::string mime = Str(document, "mime_type");
	return (name.size() > 5 && name.compare(name.size() - 5, 5, ".hvif") == 0)
		|| mime.find("hvif") != std::string::npos;
}


Media
DocumentMedia(const json& document)
{
	Media media;
	media.kind = Media::kDocument;
	const json& file = Field(document, "document");
	media.fullFileId = (int32_t)Int(file, "id");
	media.fileName = Str(document, "file_name");
	media.mimeType = Str(document, "mime_type");
	media.fileSize = FileSize(file);
	if (media.fileName.empty())
		media.fileName = "File";
	return media;
}


Media
AudioMedia(const json& audio)
{
	Media media;
	media.kind = Media::kDocument;
	const json& file = Field(audio, "audio");
	media.fullFileId = (int32_t)Int(file, "id");
	media.fileName = Str(audio, "file_name");
	media.mimeType = Str(audio, "mime_type");
	media.fileSize = FileSize(file);
	media.duration = (int32_t)Int(audio, "duration");
	// "Performer – Title" reads better than "track01.mp3"; the file is
	// still saved under its own name.
	std::string title = Str(audio, "title");
	std::string performer = Str(audio, "performer");
	if (!title.empty())
		media.title = performer.empty() ? title : performer + " \xE2\x80\x93 " + title;
	if (media.fileName.empty())
		media.fileName = title.empty() ? "Audio" : title;
	return media;
}


// Formatting of the text MessageText returns for `content`.
static std::vector<Span>
ContentSpans(const json& content, const std::string& text)
{
	std::string type = Type(content);
	const json* formatted = nullptr;
	if (type == "messageText")
		formatted = &Field(content, "text");
	else if (type == "messagePhoto" || type == "messageVideo" || type == "messageAnimation"
		|| type == "messageVoiceNote" || type == "messageDocument" || type == "messageAudio")
		formatted = &Field(content, "caption");
	std::vector<Span> spans;
	if (formatted != nullptr && Str(*formatted, "text") == text)
		spans = ParseEntities(*formatted);
	// Without link entities, links typed in plain text still get found.
	bool hasLink = false;
	for (const Span& s : spans)
		hasLink |= (s.style & kLink) != 0;
	if (!hasLink) {
		std::vector<Span> links = FindLinks(text);
		spans.insert(spans.end(), links.begin(), links.end());
	}
	return spans;
}


void
ParseMedia(const json& content, Message& m)
{
	std::string type = Type(content);
	m.media = Media();
	if (type == "messagePhoto")
		m.media = PhotoMedia(Field(content, "photo"));
	else if (type == "messageSticker")
		m.media = StickerMedia(Field(content, "sticker"));
	else if (type == "messageVideo")
		m.media = VideoMedia(Field(content, "video"), Media::kVideo, "video");
	else if (type == "messageAnimation")
		m.media = VideoMedia(Field(content, "animation"), Media::kAnimation, "animation");
	else if (type == "messageVideoNote")
		m.media = VideoMedia(Field(content, "video_note"), Media::kVideoNote, "video");
	else if (type == "messageVoiceNote")
		m.media = VoiceMedia(Field(content, "voice_note"));
	else if (type == "messageDocument" && IsHaikuIcon(Field(content, "document"))) {
		// Tiny files: fetched to draw, and opened like any document.
		m.media = DocumentMedia(Field(content, "document"));
		m.media.kind = Media::kIcon;
		m.media.fileId = m.media.fullFileId;
		return;
	}
	else if (type == "messageDocument") {
		m.media = DocumentMedia(Field(content, "document"));
		return;
	}
	else if (type == "messageAudio") {
		m.media = AudioMedia(Field(content, "audio"));
		return;
	}
	else if (type == "messageAnimatedEmoji") {
		// Telegram animates it with a sticker: its still image when Haiku
		// can decode one (in colour; Haiku's and V\OS's app_server draw
		// emoji fonts in one colour, only Renku's draws colour ones),
		// else the emoji itself, large and without a bubble.
		m.media = StickerMedia(Field(Field(content, "animated_emoji"), "sticker"));
		m.media.kind = Media::kSticker;
		if (m.media.fileId == 0) {
			m.media.width = m.media.height = 0;
			m.media.minithumbnail.clear();
		}
		m.media.emoji = Str(content, "emoji");
		m.media.bigEmoji = true;
		return;
	} else
		return;
	m.media.spoiler = Bool(content, "has_spoiler");
	m.media.secret = Bool(content, "is_secret");
	m.media.captionAbove = Bool(content, "show_caption_above_media");
}


std::string
MessageText(const json& content)
{
	std::string type = Type(content);
	if (type == "messageText")
		return Str(Field(content, "text"), "text");
	// Shown as images: only the caption is text.
	if (type == "messagePhoto" || type == "messageVideo" || type == "messageAnimation"
		|| type == "messageVoiceNote" || type == "messageDocument" || type == "messageAudio")
		return Str(Field(content, "caption"), "text");
	if (type == "messageVideoNote")
		return std::string();
	if (type == "messagePoll") {
		// The question, each option (with its share once results show) and
		// the number of votes.
		const json& poll = Field(content, "poll");
		std::string text = "Poll: " + Str(Field(poll, "question"), "text");
		const json& options = Field(poll, "options");
		bool results = Bool(poll, "can_see_results") || Bool(poll, "is_closed");
		if (options.is_array()) {
			for (const json& o : options) {
				text += "\n\xE2\x80\xA2 " + Str(Field(o, "text"), "text");
				if (results)
					text += " \xE2\x80\x93 " + std::to_string(Int(o, "vote_percentage")) + "%";
				if (Bool(o, "is_chosen"))
					text += " (your vote)";
			}
		}
		int64_t votes = Int(poll, "total_voter_count");
		text += "\n" + std::to_string(votes) + (votes == 1 ? " vote" : " votes");
		if (Bool(poll, "is_closed"))
			text += ", closed";
		return text;
	}
	if (type == "messageLocation" || type == "messageVenue") {
		const json& venue = Field(content, "venue");
		const json& location = type == "messageVenue" ? Field(venue, "location")
			: Field(content, "location");
		double lat = Field(location, "latitude").is_number()
			? Field(location, "latitude").get<double>() : 0;
		double lon = Field(location, "longitude").is_number()
			? Field(location, "longitude").get<double>() : 0;
		char coords[64], url[160];
		snprintf(coords, sizeof(coords), "%.5f, %.5f", lat, lon);
		snprintf(url, sizeof(url), "https://www.openstreetmap.org/?mlat=%.5f&mlon=%.5f#map=16/%.5f/%.5f",
			lat, lon, lat, lon);
		std::string text = type == "messageVenue"
			? "Place: " + Str(venue, "title") + "\n" + Str(venue, "address")
			: "Location: " + std::string(coords);
		return text + "\n" + url;
	}
	if (type == "messageContact") {
		const json& contact = Field(content, "contact");
		std::string name = Str(contact, "first_name");
		std::string last = Str(contact, "last_name");
		if (!last.empty())
			name += " " + last;
		return "Contact: " + name + "\n" + Str(contact, "phone_number");
	}
	if (type == "messageSticker" || type == "messageAnimatedEmoji")
		return std::string();
	std::string label = MessagePreview(content);
	// Captions are shown whole too.
	std::string caption = Str(Field(content, "caption"), "text");
	if (!caption.empty() && label.find(',') != std::string::npos)
		return label.substr(0, label.find(',')) + "\n" + caption;
	return label;
}


std::vector<int64_t>
FoundIds(const json& found)
{
	std::vector<int64_t> ids;
	const json& list = Field(found, "messages");
	if (list.is_array())
		for (const json& m : list)
			if (Int(m, "id") != 0)
				ids.push_back(Int(m, "id"));
	return ids;
}


std::vector<Reaction>
ParseReactions(const json& interactionInfo)
{
	std::vector<Reaction> out;
	const json& list = Field(Field(interactionInfo, "reactions"), "reactions");
	if (!list.is_array())
		return out;
	for (const json& r : list) {
		const json& type = Field(r, "type");
		if (Type(type) != "reactionTypeEmoji")
			continue;
		Reaction reaction{Str(type, "emoji"), (int32_t)Int(r, "total_count"), Bool(r, "is_chosen"), {}};
		const json& senders = Field(r, "recent_sender_ids");
		if (senders.is_array())
			for (const json& s : senders)
				reaction.recent.push_back(Type(s) == "messageSenderChat"
					? Int(s, "chat_id") : Int(s, "user_id"));
		out.push_back(reaction);
	}
	return out;
}


std::vector<std::string>
ParseAddedReactions(const json& added, const Names& names)
{
	std::vector<std::string> out;
	const json& list = Field(added, "reactions");
	if (!list.is_array())
		return out;
	for (const json& r : list) {
		const json& type = Field(r, "type");
		if (Type(type) != "reactionTypeEmoji")
			continue;
		const json& sender = Field(r, "sender_id");
		std::string name = Bool(r, "is_outgoing") ? "You"
			: Type(sender) == "messageSenderChat" ? names.Chat(Int(sender, "chat_id"))
			: names.User(Int(sender, "user_id"));
		if (!name.empty())
			out.push_back(Str(type, "emoji") + "\t" + name);
	}
	return out;
}


std::vector<std::string>
ParseAvailableReactions(const json& available, size_t limit)
{
	std::vector<std::string> emoji;
	for (const char* list : {"top_reactions", "recent_reactions", "popular_reactions"}) {
		const json& reactions = Field(available, list);
		if (!reactions.is_array())
			continue;
		for (const json& r : reactions) {
			const json& type = Field(r, "type");
			if (Bool(r, "needs_premium") || Type(type) != "reactionTypeEmoji")
				continue;
			std::string e = Str(type, "emoji");
			if (!e.empty() && emoji.size() < limit
				&& std::find(emoji.begin(), emoji.end(), e) == emoji.end())
				emoji.push_back(e);
		}
	}
	return emoji;
}


Message
ParseMessage(const json& message)
{
	Message m;
	m.id = Int(message, "id");
	const json& sender = Field(message, "sender_id");
	if (Type(sender) == "messageSenderChat") {
		m.senderIsChat = true;
		m.senderId = Int(sender, "chat_id");
	} else
		m.senderId = Int(sender, "user_id");
	const json& content = Field(message, "content");
	m.text = MessageText(content);
	m.spans = ContentSpans(content, m.text);
	m.date = Int(message, "date");
	m.reactions = ParseReactions(Field(message, "interaction_info"));
	m.outgoing = Bool(message, "is_outgoing");
	m.edited = Int(message, "edit_date") != 0;
	m.pinned = Bool(message, "is_pinned");
	std::string state = Type(Field(message, "sending_state"));
	m.pending = state == "messageSendingStatePending";
	m.failed = state == "messageSendingStateFailed";
	std::string type = Type(content);
	m.service = type != "messageText" && type.find("messageChat") == 0;
	ParseMedia(content, m);

	const json& reply = Field(message, "reply_to");
	if (Type(reply) == "messageReplyToMessage") {
		m.replyToId = Int(reply, "message_id");
		m.replyChatId = Int(reply, "chat_id");
		m.replyQuote = Str(Field(Field(reply, "quote"), "text"), "text");
		const json& replyContent = Field(reply, "content");
		if (replyContent.is_object())
			m.replyText = MessageText(replyContent);
	}

	const json& forward = Field(message, "forward_info");
	if (forward.is_object()) {
		m.forwarded = true;
		const json& origin = Field(forward, "origin");
		std::string originType = Type(origin);
		if (originType == "messageOriginUser")
			m.forwardUserId = Int(origin, "sender_user_id");
		else if (originType == "messageOriginHiddenUser")
			m.forwardName = Str(origin, "sender_name");
		else if (originType == "messageOriginChat")
			m.forwardChatId = Int(origin, "sender_chat_id");
		else if (originType == "messageOriginChannel")
			m.forwardChatId = Int(origin, "chat_id");
	}
	return m;
}


bool
Names::Apply(const json& object)
{
	std::string type = Type(object);
	if (type == "updateUser") {
		const json& user = Field(object, "user");
		std::string name = Str(user, "first_name");
		std::string last = Str(user, "last_name");
		if (!last.empty())
			name += (name.empty() ? "" : " ") + last;
		if (name.empty())
			name = "Deleted account";
		fUsers[Int(user, "id")] = name;
		const json& active = Field(Field(user, "usernames"), "active_usernames");
		fUsernames[Int(user, "id")] = active.is_array() && !active.empty()
			&& active[0].is_string() ? active[0].get<std::string>() : std::string();
		const json& photo = Field(user, "profile_photo");
		fUserPhotos[Int(user, "id")] = {(int32_t)Int(Field(photo, "small"), "id"),
			DecodeBase64(Str(Field(photo, "minithumbnail"), "data"))};
		return true;
	}
	if (type == "updateNewChat") {
		const json& chat = Field(object, "chat");
		fChats[Int(chat, "id")] = Str(chat, "title");
		const json& photo = Field(chat, "photo");
		fChatPhotos[Int(chat, "id")] = {(int32_t)Int(Field(photo, "small"), "id"),
			DecodeBase64(Str(Field(photo, "minithumbnail"), "data"))};
		return false;  // the chat list still wants it
	}
	if (type == "updateChatPhoto") {
		const json& photo = Field(object, "photo");
		fChatPhotos[Int(object, "chat_id")] = {(int32_t)Int(Field(photo, "small"), "id"),
			DecodeBase64(Str(Field(photo, "minithumbnail"), "data"))};
		return false;
	}
	if (type == "updateChatTitle") {
		fChats[Int(object, "chat_id")] = Str(object, "title");
		return false;
	}
	return false;
}


std::string
Names::Reactors(const Reaction& reaction) const
{
	std::string list;
	int32_t named = 0;
	for (int64_t id : reaction.recent) {
		std::string name = id < 0 ? Chat(id) : User(id);
		if (name.empty())
			continue;
		list += (named++ > 0 ? ", " : "") + name;
	}
	if (named == 0)
		return list;
	int32_t others = reaction.count - named;
	if (others == 1)
		list += " and 1 other";
	else if (others > 1)
		list += " and " + std::to_string(others) + " others";
	return list;
}


std::string
Names::ForwardOrigin(const Message& message) const
{
	if (!message.forwardName.empty())
		return message.forwardName;
	if (message.forwardUserId != 0)
		return User(message.forwardUserId);
	if (message.forwardChatId != 0)
		return Chat(message.forwardChatId);
	return std::string();
}


Photo
Names::UserPhoto(int64_t id) const
{
	auto it = fUserPhotos.find(id);
	return it == fUserPhotos.end() ? Photo() : it->second;
}


Photo
Names::ChatPhoto(int64_t id) const
{
	auto it = fChatPhotos.find(id);
	return it == fChatPhotos.end() ? Photo() : it->second;
}


Photo
Names::SenderPhoto(const Message& message) const
{
	return message.senderIsChat ? ChatPhoto(message.senderId) : UserPhoto(message.senderId);
}


std::string
Names::User(int64_t id) const
{
	auto it = fUsers.find(id);
	return it == fUsers.end() ? std::string() : it->second;
}


std::string
Names::Username(int64_t id) const
{
	auto it = fUsernames.find(id);
	return it == fUsernames.end() ? std::string() : it->second;
}


std::string
Names::Chat(int64_t id) const
{
	auto it = fChats.find(id);
	return it == fChats.end() ? std::string() : it->second;
}


std::string
Names::Sender(const Message& message) const
{
	return message.senderIsChat ? Chat(message.senderId) : User(message.senderId);
}


void
ChatHistory::_Add(const json& message)
{
	if (!message.is_object() || Int(message, "chat_id") != fChatId)
		return;
	Message m = ParseMessage(message);
	if (m.id != 0)
		fMessages[m.id] = m;
}


int
ChatHistory::AddHistory(const json& messages)
{
	const json& list = Field(messages, "messages");
	if (!list.is_array())
		return 0;
	size_t before = fMessages.size();
	// The array can hold nulls for messages that are gone.
	for (const json& message : list)
		_Add(message);
	return (int)(fMessages.size() - before);
}


bool
ChatHistory::_InTopic(const json& message) const
{
	return fTopicId == 0
		|| Int(Field(message, "topic_id"), "forum_topic_id") == fTopicId;
}


bool
ChatHistory::Apply(const json& object)
{
	std::string type = Type(object);

	if (type == "updateNewMessage") {
		const json& message = Field(object, "message");
		// Scheduled messages wait in a list of their own (Compose.h).
		if (Int(message, "chat_id") != fChatId || !fAtLatest
			|| Field(message, "scheduling_state").is_object() || !_InTopic(message))
			return false;
		_Add(message);
		return true;
	}

	if (type == "updateMessageSendSucceeded" || type == "updateMessageSendFailed") {
		// These carry the chat id only inside "message".
		const json& message = Field(object, "message");
		if (Int(message, "chat_id") != fChatId
			|| Field(message, "scheduling_state").is_object() || !_InTopic(message))
			return false;
		// Not loaded and not at the latest: adding it would skip a gap.
		if (fMessages.erase(Int(object, "old_message_id")) == 0 && !fAtLatest)
			return false;
		_Add(message);
		return true;
	}

	if (Int(object, "chat_id") != fChatId)
		return false;

	if (type == "updateDeleteMessages") {
		// Also how self-destructing messages go when their timer runs out.
		// from_cache: only dropped from TDLib's cache, still on the server.
		if (Bool(object, "from_cache") && !Bool(object, "is_permanent"))
			return false;
		bool changed = false;
		const json& ids = Field(object, "message_ids");
		if (ids.is_array())
			for (const json& id : ids)
				changed |= fMessages.erase(ToInt64(id)) > 0;
		return changed;
	}
	if (type == "updateMessageContent") {
		auto it = fMessages.find(Int(object, "message_id"));
		if (it == fMessages.end())
			return false;
		const json& content = Field(object, "new_content");
		it->second.text = MessageText(content);
		it->second.spans = ContentSpans(content, it->second.text);
		ParseMedia(content, it->second);
		return true;
	}
	if (type == "updateMessageEdited") {
		auto it = fMessages.find(Int(object, "message_id"));
		if (it == fMessages.end())
			return false;
		it->second.edited = true;
		return true;
	}
	if (type == "updateMessageIsPinned") {
		auto it = fMessages.find(Int(object, "message_id"));
		if (it == fMessages.end())
			return false;
		it->second.pinned = Bool(object, "is_pinned");
		return false;  // nothing drawn changes
	}
	if (type == "updateMessageInteractionInfo") {
		auto it = fMessages.find(Int(object, "message_id"));
		if (it == fMessages.end())
			return false;
		it->second.reactions = ParseReactions(Field(object, "interaction_info"));
		return true;
	}
	if (type == "updateChatReadOutbox") {
		fLastReadOutbox = Int(object, "last_read_outbox_message_id");
		return true;
	}
	return false;
}


std::vector<Message>
ChatHistory::Sorted() const
{
	std::vector<Message> out;
	for (const auto& [id, message] : fMessages)
		out.push_back(message);
	return out;  // std::map keeps ids ascending: oldest first
}


const Message*
ChatHistory::Find(int64_t id) const
{
	auto it = fMessages.find(id);
	return it == fMessages.end() ? nullptr : &it->second;
}


std::vector<int64_t>
ChatHistory::TakeMissingReplies()
{
	std::vector<int64_t> out;
	for (const auto& [id, message] : fMessages) {
		int64_t target = message.replyToId;
		bool sameChat = message.replyChatId == 0 || message.replyChatId == fChatId;
		if (target == 0 || !sameChat || !message.replyText.empty())
			continue;
		if (fMessages.count(target) || fReplyTargets.count(target)
			|| fRequestedReplies.count(target))
			continue;
		fRequestedReplies.insert(target);
		out.push_back(target);
	}
	return out;
}


void
ChatHistory::AddReplyTarget(const json& message)
{
	if (Type(message) != "message" || Int(message, "chat_id") != fChatId)
		return;
	Message m = ParseMessage(message);
	fReplyTargets[m.id] = m;
}


void
ChatHistory::AddReplyTargets(const json& messages)
{
	const json& list = Field(messages, "messages");
	if (!list.is_array())
		return;
	for (const json& message : list)
		AddReplyTarget(message);
}


const Message*
ChatHistory::ReplyTarget(const Message& message) const
{
	if (message.replyToId == 0)
		return nullptr;
	if (const Message* m = Find(message.replyToId))
		return m;
	auto it = fReplyTargets.find(message.replyToId);
	return it == fReplyTargets.end() ? nullptr : &it->second;
}


int64_t
ChatHistory::NewestId() const
{
	return fMessages.empty() ? 0 : fMessages.rbegin()->first;
}


int64_t
ChatHistory::OldestId() const
{
	return fMessages.empty() ? 0 : fMessages.begin()->first;
}


std::vector<int64_t>
ChatHistory::TakeUnviewed()
{
	std::vector<int64_t> out;
	for (const auto& [id, message] : fMessages) {
		if (message.outgoing || message.pending || fViewed.count(id))
			continue;
		fViewed.insert(id);
		out.push_back(id);
	}
	return out;
}


namespace request {

json
OpenChat(int64_t chatId)
{
	return {{"@type", "openChat"}, {"chat_id", chatId}};
}


json
CloseChat(int64_t chatId)
{
	return {{"@type", "closeChat"}, {"chat_id", chatId}};
}


json
History(int64_t chatId, int64_t fromMessageId, int limit)
{
	return {{"@type", "getChatHistory"}, {"chat_id", chatId},
		{"from_message_id", fromMessageId}, {"offset", 0}, {"limit", limit},
		{"only_local", false}, {"@extra", "history:" + std::to_string(chatId)}};
}


json
HistoryAround(int64_t chatId, int64_t messageId, int before, int after)
{
	// TDLib: a negative offset includes that many newer messages; the limit
	// counts them too and must be larger.
	return {{"@type", "getChatHistory"}, {"chat_id", chatId},
		{"from_message_id", messageId}, {"offset", -after}, {"limit", before + after + 1},
		{"only_local", false}, {"@extra", "history:" + std::to_string(chatId)}};
}


json
HistoryNewer(int64_t chatId, int64_t messageId, int count)
{
	return HistoryAround(chatId, messageId, 0, count);
}


json
ViewMessages(int64_t chatId, const std::vector<int64_t>& ids)
{
	return {{"@type", "viewMessages"}, {"chat_id", chatId}, {"message_ids", ids},
		{"force_read", false}};
}


static json
TextContent(const std::string& text, const json& entities = json())
{
	// clear_draft: a sent message replaces the chat's draft, as in the
	// official apps. TDLib finds @usernames, links and hashtags itself;
	// `entities` adds mentions of people without a username.
	json formatted = {{"@type", "formattedText"}, {"text", text}};
	if (entities.is_array() && !entities.empty())
		formatted["entities"] = entities;
	return {{"@type", "inputMessageText"}, {"text", formatted}, {"clear_draft", true}};
}


json
SendText(int64_t chatId, const std::string& text, int64_t replyTo, const json& entities)
{
	json request = {{"@type", "sendMessage"}, {"chat_id", chatId},
		{"input_message_content", TextContent(text, entities)}};
	AddReply(request, replyTo);
	return request;
}


json
EditText(int64_t chatId, int64_t messageId, const std::string& text, const json& entities)
{
	return {{"@type", "editMessageText"}, {"chat_id", chatId},
		{"message_id", messageId}, {"input_message_content", TextContent(text, entities)},
		{"@extra", "edit"}};
}


static json Caption(const std::string& text);


json
EditCaption(int64_t chatId, int64_t messageId, const std::string& caption)
{
	return {{"@type", "editMessageCaption"}, {"chat_id", chatId},
		{"message_id", messageId}, {"caption", Caption(caption)}, {"@extra", "edit"}};
}


json
Delete(int64_t chatId, const std::vector<int64_t>& ids, bool forEveryone)
{
	return {{"@type", "deleteMessages"}, {"chat_id", chatId},
		{"message_ids", ids}, {"revoke", forEveryone}, {"@extra", "delete"}};
}


json
GetMessage(int64_t chatId, int64_t messageId, const std::string& extra)
{
	return {{"@type", "getMessage"}, {"chat_id", chatId},
		{"message_id", messageId}, {"@extra", extra}};
}


json
GetMessages(int64_t chatId, const std::vector<int64_t>& ids, const std::string& extra)
{
	return {{"@type", "getMessages"}, {"chat_id", chatId}, {"message_ids", ids},
		{"@extra", extra}};
}


json
Forward(int64_t toChatId, int64_t fromChatId, const std::vector<int64_t>& ids)
{
	return {{"@type", "forwardMessages"}, {"chat_id", toChatId}, {"from_chat_id", fromChatId},
		{"message_ids", ids}, {"send_copy", false}, {"remove_caption", false},
		{"@extra", "forward"}};
}


json
SearchChat(int64_t chatId, const std::string& query, int limit)
{
	return {{"@type", "searchChatMessages"}, {"chat_id", chatId}, {"query", query},
		{"from_message_id", 0}, {"offset", 0}, {"limit", limit},
		{"filter", {{"@type", "searchMessagesFilterEmpty"}}},
		{"@extra", "search:" + std::to_string(chatId)}};
}


json
React(int64_t chatId, int64_t messageId, const std::string& emoji, bool add)
{
	json request = {{"@type", add ? "addMessageReaction" : "removeMessageReaction"},
		{"chat_id", chatId}, {"message_id", messageId},
		{"reaction_type", {{"@type", "reactionTypeEmoji"}, {"emoji", emoji}}}};
	if (add) {
		request["is_big"] = false;
		request["update_recent_reactions"] = true;
	}
	return request;
}


json
AddedReactions(int64_t chatId, int64_t messageId, int32_t limit, const std::string& extra)
{
	return {{"@type", "getMessageAddedReactions"}, {"chat_id", chatId},
		{"message_id", messageId}, {"reaction_type", nullptr}, {"offset", ""},
		{"limit", limit}, {"@extra", extra}};
}


json
AvailableReactions(int64_t chatId, int64_t messageId, const std::string& extra)
{
	return {{"@type", "getMessageAvailableReactions"}, {"chat_id", chatId},
		{"message_id", messageId}, {"row_size", 8}, {"@extra", extra}};
}


json
OpenContent(int64_t chatId, int64_t messageId)
{
	return {{"@type", "openMessageContent"}, {"chat_id", chatId},
		{"message_id", messageId}};
}


static json
Caption(const std::string& text)
{
	return {{"@type", "formattedText"}, {"text", text}};
}


void
AddReply(json& request, int64_t replyTo)
{
	if (replyTo != 0)
		request["reply_to"] = {{"@type", "inputMessageReplyToMessage"},
			{"message_id", replyTo}};
}


json
SendPhoto(int64_t chatId, const std::string& path, int32_t width, int32_t height,
	const std::string& caption, int64_t replyTo)
{
	json request = {{"@type", "sendMessage"}, {"chat_id", chatId},
		{"input_message_content", {{"@type", "inputMessagePhoto"},
			{"photo", {{"@type", "inputPhoto"},
				{"photo", {{"@type", "inputFileLocal"}, {"path", path}}},
				{"width", width}, {"height", height}}},
			{"caption", Caption(caption)}}}};
	AddReply(request, replyTo);
	return request;
}


json
SendDocument(int64_t chatId, const std::string& path, const std::string& caption,
	int64_t replyTo)
{
	json request = {{"@type", "sendMessage"}, {"chat_id", chatId},
		{"input_message_content", {{"@type", "inputMessageDocument"},
			{"document", {{"@type", "inputDocument"},
				{"document", {{"@type", "inputFileLocal"}, {"path", path}}}}},
			{"caption", Caption(caption)}}}};
	AddReply(request, replyTo);
	return request;
}


// What goes inside sendMessage or sendMessageAlbum for one file.
static json
FileContent(const OutgoingFile& file, const json& caption)
{
	json input = {{"@type", "inputFileLocal"}, {"path", file.path}};
	switch (file.kind) {
		case OutgoingFile::kPhoto:
			return {{"@type", "inputMessagePhoto"},
				{"photo", {{"@type", "inputPhoto"}, {"photo", input},
					{"width", file.width}, {"height", file.height}}},
				{"caption", caption}};
		case OutgoingFile::kVideo:
			return {{"@type", "inputMessageVideo"},
				{"video", {{"@type", "inputVideo"}, {"video", input},
					{"duration", file.duration}, {"width", file.width},
					{"height", file.height}, {"supports_streaming", true}}},
				{"caption", caption}};
		case OutgoingFile::kAnimation:
			return {{"@type", "inputMessageAnimation"},
				{"animation", {{"@type", "inputAnimation"}, {"animation", input},
					{"duration", file.duration}, {"width", file.width},
					{"height", file.height}}},
				{"caption", caption}};
		default:
			return {{"@type", "inputMessageDocument"},
				{"document", {{"@type", "inputDocument"}, {"document", input}}},
				{"caption", caption}};
	}
}


std::vector<json>
SendFiles(int64_t chatId, const std::vector<OutgoingFile>& files, const std::string& caption,
	int64_t replyTo)
{
	return SendFilesFormatted(chatId, files, Caption(caption), replyTo);
}


std::vector<json>
SendFilesFormatted(int64_t chatId, const std::vector<OutgoingFile>& files, const json& caption,
	int64_t replyTo)
{
	std::vector<json> requests;
	json text = caption;
	for (size_t i = 0; i < files.size(); ) {
		// A run of photos and videos, up to ten: one album.
		auto inAlbum = [](const OutgoingFile& f) {
			return f.kind == OutgoingFile::kPhoto || f.kind == OutgoingFile::kVideo;
		};
		size_t end = i + 1;
		if (inAlbum(files[i])) {
			while (end < files.size() && end - i < 10 && inAlbum(files[end]))
				end++;
		}
		json request;
		if (end - i == 1) {
			request = {{"@type", "sendMessage"}, {"chat_id", chatId},
				{"input_message_content", FileContent(files[i], text)}};
		} else {
			json contents = json::array();
			for (size_t k = i; k < end; k++)
				contents.push_back(FileContent(files[k], k == i ? text : Caption(std::string())));
			request = {{"@type", "sendMessageAlbum"}, {"chat_id", chatId},
				{"input_message_contents", contents}};
		}
		AddReply(request, requests.empty() ? replyTo : 0);
		requests.push_back(request);
		text = Caption(std::string());   // the caption goes with the first only
		i = end;
	}
	return requests;
}


json
EditMedia(int64_t chatId, int64_t messageId, const OutgoingFile& file,
	const std::string& caption)
{
	return EditMediaFormatted(chatId, messageId, file, Caption(caption));
}


json
EditMediaFormatted(int64_t chatId, int64_t messageId, const OutgoingFile& file,
	const json& caption)
{
	return {{"@type", "editMessageMedia"}, {"chat_id", chatId},
		{"message_id", messageId}, {"input_message_content", FileContent(file, caption)},
		{"@extra", "edit"}};
}


json
Properties(int64_t chatId, int64_t messageId, const std::string& extra)
{
	return {{"@type", "getMessageProperties"}, {"chat_id", chatId},
		{"message_id", messageId}, {"@extra", extra}};
}


json
Typing(int64_t chatId, bool typing)
{
	return {{"@type", "sendChatAction"}, {"chat_id", chatId},
		{"action", {{"@type", typing ? "chatActionTyping" : "chatActionCancel"}}}};
}


json
Online(bool online)
{
	return {{"@type", "setOption"}, {"name", "online"},
		{"value", {{"@type", "optionValueBoolean"}, {"value", online}}}};
}


json
ForumTopics(int64_t chatId)
{
	return {{"@type", "getForumTopics"}, {"chat_id", chatId}, {"query", ""},
		{"offset_date", 0}, {"offset_message_id", 0}, {"offset_forum_topic_id", 0},
		{"limit", 100}, {"@extra", "topics:" + std::to_string(chatId)}};
}


json
MoreForumTopics(int64_t chatId, const json& forumTopics)
{
	const json& topics = Field(forumTopics, "topics");
	if (!topics.is_array() || topics.empty() || Int(forumTopics, "next_offset_date") == 0)
		return json();
	json request = ForumTopics(chatId);
	request["offset_date"] = Int(forumTopics, "next_offset_date");
	request["offset_message_id"] = Int(forumTopics, "next_offset_message_id");
	request["offset_forum_topic_id"] = Int(forumTopics, "next_offset_forum_topic_id");
	return request;
}


json
CreateTopic(int64_t chatId, const std::string& name)
{
	// Telegram's first topic colour; the server wants one of its six.
	return {{"@type", "createForumTopic"}, {"chat_id", chatId}, {"name", name},
		{"is_name_implicit", false},
		{"icon", {{"@type", "forumTopicIcon"}, {"color", 0x6FB9F0}, {"custom_emoji_id", 0}}},
		{"@extra", "topic_new"}};
}


json
RenameTopic(int64_t chatId, int32_t topicId, const std::string& name)
{
	return {{"@type", "editForumTopic"}, {"chat_id", chatId}, {"forum_topic_id", topicId},
		{"name", name}, {"edit_icon_custom_emoji", false}, {"icon_custom_emoji_id", 0},
		{"@extra", "topic_edit"}};
}


json
CloseTopic(int64_t chatId, int32_t topicId, bool closed)
{
	return {{"@type", "toggleForumTopicIsClosed"}, {"chat_id", chatId},
		{"forum_topic_id", topicId}, {"is_closed", closed}, {"@extra", "topic_edit"}};
}


json
GetTopic(int64_t chatId, int32_t topicId)
{
	return {{"@type", "getForumTopic"}, {"chat_id", chatId}, {"forum_topic_id", topicId},
		{"@extra", "topic:" + std::to_string(chatId) + ":" + std::to_string(topicId)}};
}


json
TopicIcons(const std::vector<int64_t>& customEmojiIds)
{
	return {{"@type", "getCustomEmojiStickers"}, {"custom_emoji_ids", customEmojiIds},
		{"@extra", "topic_icons"}};
}


void
InTopic(json& request, int32_t topicId)
{
	if (topicId == 0)
		return;
	std::string type = Type(request);
	if (type == "getChatHistory") {
		// The same paging fields; only_local isn't one of them.
		request["@type"] = "getForumTopicHistory";
		request["forum_topic_id"] = topicId;
		request.erase("only_local");
		request["@extra"] = Str(request, "@extra") + ":" + std::to_string(topicId);
	} else if (type == "sendMessage" || type == "sendMessageAlbum"
		|| type == "forwardMessages" || type == "searchChatMessages"
		|| type == "sendChatAction") {
		request["topic_id"] = {{"@type", "messageTopicForum"}, {"forum_topic_id", topicId}};
	}
}

} // namespace request


void
ParseTopicInfo(const json& info, Topic& topic)
{
	topic.id = (int32_t)Int(info, "forum_topic_id");
	topic.name = Str(info, "name");
	topic.closed = Bool(info, "is_closed");
	const json& icon = Field(info, "icon");
	topic.color = (uint32_t)Int(icon, "color");
	topic.customEmojiId = Int(icon, "custom_emoji_id");
}


Topic
ParseTopic(const json& forumTopic)
{
	Topic topic;
	ParseTopicInfo(Field(forumTopic, "info"), topic);
	topic.unread = (int32_t)Int(forumTopic, "unread_count");
	topic.mentions = (int32_t)Int(forumTopic, "unread_mention_count");
	topic.lastReadInbox = Int(forumTopic, "last_read_inbox_message_id");
	topic.lastMessageId = Int(Field(forumTopic, "last_message"), "id");
	return topic;
}


std::vector<Topic>
ParseTopics(const json& forumTopics)
{
	std::vector<Topic> topics;
	const json& list = Field(forumTopics, "topics");
	if (!list.is_array())
		return topics;
	for (const json& t : list)
		topics.push_back(ParseTopic(t));
	return topics;
}


void
TopicList::Reset(int64_t chatId)
{
	fChatId = chatId;
	fTopics.clear();
}


const Topic*
TopicList::Find(int32_t id) const
{
	for (const Topic& t : fTopics)
		if (t.id == id)
			return &t;
	return nullptr;
}


Topic*
TopicList::_Find(int32_t id)
{
	for (Topic& t : fTopics)
		if (t.id == id)
			return &t;
	return nullptr;
}


void
TopicList::Set(const Topic& topic)
{
	if (Topic* known = _Find(topic.id))
		*known = topic;
	else
		fTopics.push_back(topic);
}


bool
TopicList::Apply(const json& update, std::vector<int32_t>& ask)
{
	if (fChatId == 0)
		return false;
	const std::string type = Type(update);
	if (type == "updateForumTopicInfo") {
		// Created, renamed, closed or reopened.
		const json& info = Field(update, "info");
		if (Int(info, "chat_id") != fChatId)
			return false;
		int32_t id = (int32_t)Int(info, "forum_topic_id");
		Topic* t = _Find(id);
		if (t == nullptr) {
			fTopics.push_back(Topic());
			t = &fTopics.back();
		}
		ParseTopicInfo(info, *t);
		return true;
	}
	if (type == "updateForumTopic") {
		// Read here or elsewhere, or marked unread.
		if (Int(update, "chat_id") != fChatId)
			return false;
		int32_t id = (int32_t)Int(update, "forum_topic_id");
		Topic* t = _Find(id);
		if (t == nullptr) {
			ask.push_back(id);
			return false;
		}
		t->mentions = (int32_t)Int(update, "unread_mention_count");
		int64_t read = Int(update, "last_read_inbox_message_id");
		if (read != t->lastReadInbox) {
			t->lastReadInbox = read;
			if (t->lastMessageId != 0 && read >= t->lastMessageId)
				t->unread = 0;
			else
				ask.push_back(id);   // how many are left isn't said
		}
		return true;
	}
	bool sent = type == "updateMessageSendSucceeded";
	if (type != "updateNewMessage" && !sent)
		return false;
	const json& m = Field(update, "message");
	if (Int(m, "chat_id") != fChatId)
		return false;
	int32_t id = (int32_t)Int(Field(m, "topic_id"), "forum_topic_id");
	if (id == 0)
		return false;
	Topic* t = _Find(id);
	if (t == nullptr) {
		// A topic not listed yet (new, or the list still coming).
		ask.push_back(id);
		return false;
	}
	// Ours being sent has a temporary id, larger than the real one to come.
	if (!Field(m, "sending_state").is_object()) {
		int64_t messageId = Int(m, "id");
		if (messageId > t->lastMessageId)
			t->lastMessageId = messageId;
	}
	if (!sent && !Bool(m, "is_outgoing") && Int(m, "id") > t->lastReadInbox) {
		t->unread++;
		if (Bool(m, "contains_unread_mention"))
			t->mentions++;
	}
	return true;
}


int32_t
TopicList::TotalUnread() const
{
	int32_t total = 0;
	for (const Topic& t : fTopics)
		total += t.unread;
	return total;
}


int32_t
TopicList::TotalMentions() const
{
	int32_t total = 0;
	for (const Topic& t : fTopics)
		total += t.mentions;
	return total;
}


std::string
TopicLabel(const std::string& name, bool closed, int32_t unread, int32_t mentions)
{
	std::string label = name;
	if (closed)
		label += " (closed)";
	if (unread > 0)
		label += " (" + std::to_string(unread) + ")";
	if (mentions > 0)
		label += " @";
	return label;
}

} // namespace pp
