// SPDX-License-Identifier: GPL-3.0-or-later
// The open chat's messages, kept from TDLib history replies and updates,
// and the requests a well-behaved client sends around it.
#pragma once

#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "Format.h"
#include "Json.h"

namespace pp {

// A photo or sticker in a message, as far as showing it goes.
struct Media {
	enum Kind { kNone, kPhoto, kSticker, kVideo, kAnimation, kVideoNote, kVoice, kIcon,
		kDocument } kind = kNone;
	int32_t fileId = 0;        // what to show in the bubble (0: nothing to fetch)
	int32_t fullFileId = 0;    // the largest photo, for opening in a viewer
	int32_t width = 0;         // size of what's shown, in pixels
	int32_t height = 0;
	std::string minithumbnail; // tiny inline JPEG (decoded), shown blurred first
	bool spoiler = false;      // hidden until clicked
	bool secret = false;       // self-destructing: hidden until opened
	bool captionAbove = false; // the caption goes above it (kept when edited)
	std::string emoji;         // stickers: shown when there's no image
	// Animated stickers: the .tgs (Lottie) or .webm file that plays; GIFs:
	// their silent .mp4, which plays in the bubble.
	int32_t animationFileId = 0;
	enum { kStill = 0, kTgs = 1, kWebm = 2, kMp4 = 3 };
	int32_t animationFormat = kStill;
	bool bigEmoji = false;     // a message of one emoji, drawn large
	int32_t duration = 0;      // videos and voice messages, seconds
	std::string waveform;      // voice messages: one 0..31 level per byte
	// Documents and music (and icons, which are documents too): the name
	// to show and save as, the size and the type Telegram was told.
	std::string fileName;
	std::string title;         // music: "Performer – Title", if tagged
	int64_t fileSize = 0;
	std::string mimeType;
};

// Picks the photo size to show in a bubble about `maxSide` pixels wide:
// the smallest that is at least that big, or else the largest.
Media PhotoMedia(const json& photo, int maxSide = 480);
Media StickerMedia(const json& sticker);
// Videos, GIFs and round video messages: their still thumbnail in the
// bubble, the file itself to open in a player.
Media VideoMedia(const json& video, Media::Kind kind, const char* fileField);

// Voice messages: the file to play, its length and its waveform.
Media VoiceMedia(const json& voiceNote);
// Telegram packs a voice message's waveform as 5-bit levels, low bits
// first; this gives one level (0..31) per byte.
std::string UnpackWaveform(const std::string& packed);

// A Haiku vector icon (HVIF) sent as a file: drawn in the bubble.
bool IsHaikuIcon(const json& document);

// A file sent as a document, or a music file: shown as a card to open or
// save, downloaded only when asked for.
Media DocumentMedia(const json& document);
Media AudioMedia(const json& audio);

std::string DecodeBase64(const std::string& text);

// Photos, videos, GIFs and round video messages can open in Powergram's
// own viewer; other files go to the application for their type.
bool ViewsInApp(Media::Kind kind);
// GIFs (Telegram's "animations", silent MP4s) play over and over.
inline bool LoopsInViewer(Media::Kind kind) { return kind == Media::kAnimation; }
// A position or length in a player: "0:07", "12:05", "1:02:03".
std::string PlayerTime(double seconds);

struct Reaction {
	std::string emoji;
	int32_t count = 0;
	bool chosen = false;   // ours
	// A few who reacted (TDLib's recent_sender_ids, absent in channels):
	// user ids, and the ids of chats that reacted (always negative).
	std::vector<int64_t> recent;
};

// The emoji reactions in an interaction_info (custom and paid ones skipped).
std::vector<Reaction> ParseReactions(const json& interactionInfo);

class Names;

// Everyone who reacted (getMessageAddedReactions), one "emoji\tname" line
// each, "You" for us; emoji reactions only, people without a name skipped.
std::vector<std::string> ParseAddedReactions(const json& added, const Names& names);

// The emoji reactions a message allows (getMessageAvailableReactions):
// the top ones first, then recent and popular, without premium-only and
// custom emoji ones, each once, at most `limit`.
std::vector<std::string> ParseAvailableReactions(const json& availableReactions,
	size_t limit = 12);

struct Message {
	int64_t id = 0;
	int64_t senderId = 0;      // user id, or chat id when senderIsChat
	bool senderIsChat = false;
	std::string text;          // full text, or a label such as "Photo"
	int64_t date = 0;
	bool outgoing = false;
	bool edited = false;
	bool pending = false;      // still being sent
	bool failed = false;
	bool service = false;      // "joined the group" and the like
	bool pinned = false;

	// Reply: the message answered, in this chat or (with replyText filled
	// from TDLib's copy) another one.
	int64_t replyToId = 0;
	int64_t replyChatId = 0;
	std::string replyQuote;    // the quoted part, if the sender picked one
	std::string replyText;     // TDLib's copy of a message from another chat

	// Forwarded: from a user, a chat, or someone who hides their account.
	bool forwarded = false;
	int64_t forwardUserId = 0;
	int64_t forwardChatId = 0;
	std::string forwardName;

	Media media;
	std::vector<Span> spans;   // formatting and links in `text`
	std::vector<Reaction> reactions;
};

// A profile picture: the small (160 px) file and its tiny inline JPEG.
struct Photo {
	int32_t fileId = 0;
	std::string preview;
};

// Names and profile pictures of users and chats, for message senders.
class Names {
public:
	// Takes updateUser and updateNewChat/updateChatTitle; true if it was one.
	bool Apply(const json& object);
	std::string User(int64_t id) const;
	// The user's first active username, without the @; "" if none.
	std::string Username(int64_t id) const;
	std::string Chat(int64_t id) const;
	std::string Sender(const Message& message) const;
	Photo SenderPhoto(const Message& message) const;
	Photo UserPhoto(int64_t id) const;
	Photo ChatPhoto(int64_t id) const;
	// "Forwarded from …" name, or "" if unknown.
	std::string ForwardOrigin(const Message& message) const;
	// Who reacted, for a tooltip: "Ann, Bob and 3 others"; "" if no names.
	std::string Reactors(const Reaction& reaction) const;

private:
	std::map<int64_t, std::string> fUsers;
	std::map<int64_t, std::string> fUsernames;
	std::map<int64_t, std::string> fChats;
	std::map<int64_t, Photo> fUserPhotos;
	std::map<int64_t, Photo> fChatPhotos;
};

class ChatHistory {
public:
	// A forum topic's history (`topicId`), or the whole chat's (0).
	explicit ChatHistory(int64_t chatId = 0, int32_t topicId = 0)
		: fChatId(chatId), fTopicId(topicId) {}

	int64_t ChatId() const { return fChatId; }
	int32_t TopicId() const { return fTopicId; }

	// Updates about this chat's messages; true if what's shown changed.
	bool Apply(const json& object);
	// A "messages" reply to getChatHistory; returns how many were new.
	int AddHistory(const json& messages);

	std::vector<Message> Sorted() const;
	const Message* Find(int64_t id) const;

	// Reply targets in this chat that aren't loaded: fetch each once with
	// getMessage and hand the answer to AddReplyTarget.
	std::vector<int64_t> TakeMissingReplies();
	void AddReplyTarget(const json& message);
	// A "messages" reply to getMessages for reply targets (nulls allowed).
	void AddReplyTargets(const json& messages);
	// The replied-to message for `message`, from the history or the
	// fetched targets; nullptr if not known (yet).
	const Message* ReplyTarget(const Message& message) const;
	int64_t OldestId() const;
	int64_t NewestId() const;

	// Whether the loaded history reaches the chat's newest message. While
	// it doesn't (opened at the first unread one), new messages aren't
	// added: they'd leave a gap; they load when scrolling down.
	bool AtLatest() const { return fAtLatest; }
	void SetAtLatest(bool atLatest) { fAtLatest = atLatest; }
	size_t Size() const { return fMessages.size(); }

	// Incoming messages not yet reported with viewMessages; marks them.
	std::vector<int64_t> TakeUnviewed();

	int64_t LastReadOutbox() const { return fLastReadOutbox; }
	void SetLastReadOutbox(int64_t id) { fLastReadOutbox = id; }

private:
	void _Add(const json& message);
	// False for a message of another topic while one is open.
	bool _InTopic(const json& message) const;

	int64_t fChatId;
	int32_t fTopicId;
	std::map<int64_t, Message> fMessages;
	std::set<int64_t> fViewed;
	std::map<int64_t, Message> fReplyTargets;
	std::set<int64_t> fRequestedReplies;
	int64_t fLastReadOutbox = 0;
	bool fAtLatest = true;
};

// Text for a message as shown in the chat: the whole text of a text
// message, or MessagePreview's label for anything else.
std::string MessageText(const json& content);
// Parses a message's content into `message.media` (or clears it).
void ParseMedia(const json& content, Message& message);

Message ParseMessage(const json& message);

// The message ids in a foundChatMessages (or messages) reply, in its order.
std::vector<int64_t> FoundIds(const json& found);

namespace request {

json OpenChat(int64_t chatId);
json CloseChat(int64_t chatId);
// The page of history before `fromMessageId` (0: the newest).
json History(int64_t chatId, int64_t fromMessageId, int limit);
// `before` messages up to `messageId` and `after` newer ones.
json HistoryAround(int64_t chatId, int64_t messageId, int before, int after);
// Up to `count` messages newer than `messageId`.
json HistoryNewer(int64_t chatId, int64_t messageId, int count);
json ViewMessages(int64_t chatId, const std::vector<int64_t>& ids);
// Makes `request` a reply to `replyTo` (0: not a reply).
void AddReply(json& request, int64_t replyTo);
json SendText(int64_t chatId, const std::string& text, int64_t replyTo = 0,
	const json& entities = json());
json EditText(int64_t chatId, int64_t messageId, const std::string& text,
	const json& entities = json());
// A photo's, video's or file's caption (editMessageText is for text only).
json EditCaption(int64_t chatId, int64_t messageId, const std::string& caption);
json Delete(int64_t chatId, const std::vector<int64_t>& ids, bool forEveryone);
json GetMessage(int64_t chatId, int64_t messageId, const std::string& extra);
json GetMessages(int64_t chatId, const std::vector<int64_t>& ids, const std::string& extra);
json Properties(int64_t chatId, int64_t messageId, const std::string& extra);
// Tells Telegram a message's content was opened: starts the timer of a
// self-destructing photo, as the official apps do.
json OpenContent(int64_t chatId, int64_t messageId);
json Forward(int64_t toChatId, int64_t fromChatId, const std::vector<int64_t>& ids);
// Messages in a chat matching `query` (Telegram searches, case-insensitively),
// newest first.
json SearchChat(int64_t chatId, const std::string& query, int limit);
json React(int64_t chatId, int64_t messageId, const std::string& emoji, bool add);
json AvailableReactions(int64_t chatId, int64_t messageId, const std::string& extra);
// Who reacted, all reactions, the first `limit` (TDLib allows 100).
json AddedReactions(int64_t chatId, int64_t messageId, int32_t limit, const std::string& extra);
// Sends a local file: a photo (with its size) or any file as a document.
json SendPhoto(int64_t chatId, const std::string& path, int32_t width, int32_t height,
	const std::string& caption, int64_t replyTo = 0);
json SendDocument(int64_t chatId, const std::string& path, const std::string& caption,
	int64_t replyTo = 0);
json Typing(int64_t chatId, bool typing);
json Online(bool online);
// The forum's topics, 100 at a time (extra "topics:<chat id>").
json ForumTopics(int64_t chatId);
// The next page after a forumTopics reply; null if that was the last one.
json MoreForumTopics(int64_t chatId, const json& forumTopics);
json CreateTopic(int64_t chatId, const std::string& name);
json RenameTopic(int64_t chatId, int32_t topicId, const std::string& name);
json CloseTopic(int64_t chatId, int32_t topicId, bool closed);
// One topic, for its unread count (extra "topic:<chat id>").
json GetTopic(int64_t chatId, int32_t topicId);
// The stickers of topic icons (extra "topic_icons").
json TopicIcons(const std::vector<int64_t>& customEmojiIds);
// Points a request for the open chat at forum topic `topicId` (0: leaves
// it): history comes from the topic, with ":<topic>" after its "@extra",
// and sends, forwards, searches and typing go to it.
void InTopic(json& request, int32_t topicId);

} // namespace request

// A forum topic, for the chat header's topic menu.
struct Topic {
	int32_t id = 0;
	std::string name;
	int32_t unread = 0;
	int32_t mentions = 0;       // unread messages mentioning or replying to us
	int64_t lastReadInbox = 0;  // incoming messages up to this id were read
	int64_t lastMessageId = 0;
	bool closed = false;
	uint32_t color = 0;         // its icon's colour, 0xRRGGBB
	int64_t customEmojiId = 0;  // its icon, a custom emoji; 0: the colour
};

// A forumTopic.
Topic ParseTopic(const json& forumTopic);
// Its forumTopicInfo part, into `topic` (the rest kept).
void ParseTopicInfo(const json& info, Topic& topic);
// The topics in a forumTopics reply, in its order.
std::vector<Topic> ParseTopics(const json& forumTopics);

// The open forum's topics, their unread and mention counts kept live.
// updateForumTopic carries the new read position but no unread count, so a
// topic read only part of the way has to be asked for again (`ask`); new
// messages are counted here.
class TopicList {
public:
	explicit TopicList(int64_t chatId = 0) : fChatId(chatId) {}

	// Another chat: no topics until they come.
	void Reset(int64_t chatId);
	int64_t ChatId() const { return fChatId; }
	bool Empty() const { return fTopics.empty(); }
	const std::vector<Topic>& Topics() const { return fTopics; }
	const Topic* Find(int32_t id) const;
	// A topic as TDLib gave it (forumTopic): added, or replacing ours.
	void Set(const Topic& topic);

	// Applies updateForumTopicInfo, updateForumTopic, updateNewMessage and
	// updateMessageSendSucceeded for this chat; true if a topic changed.
	// Topics whose unread count is no longer known, or that aren't known
	// at all, go into `ask` (for getForumTopic).
	bool Apply(const json& update, std::vector<int32_t>& ask);

	// For All messages: the topics' unread messages and mentions.
	int32_t TotalUnread() const;
	int32_t TotalMentions() const;

private:
	Topic* _Find(int32_t id);

	int64_t fChatId;
	std::vector<Topic> fTopics;
};

// A topic menu item's label: "Bugs (3)", "Bugs (closed)", "Bugs (3) @"
// with unread mentions.
std::string TopicLabel(const std::string& name, bool closed, int32_t unread,
	int32_t mentions);

// A file being sent, as found on disk: a photo, a video Telegram plays
// (with its size and length), a GIF (sent as an animation, which loops),
// or anything else as a document.
struct OutgoingFile {
	enum Kind { kPhoto, kVideo, kDocument, kAnimation } kind = kDocument;
	std::string path;
	int32_t width = 0;
	int32_t height = 0;
	int32_t duration = 0;   // videos, seconds
};

// Whether a video file goes as a video (MP4 and QuickTime, which every
// Telegram app plays) rather than as a document; by MIME type or name.
bool IsPlayableVideo(const std::string& mimeType, const std::string& path);
// Whether an image is a GIF, which goes as an animation rather than a
// still photo; by MIME type or name.
bool IsGif(const std::string& mimeType, const std::string& path);

namespace request {

// The requests that send files picked or dropped together: photos and
// videos next to each other go as albums of up to ten, documents and GIFs
// one by one. The caption goes with the first file and the reply with the first
// message.
std::vector<json> SendFiles(int64_t chatId, const std::vector<OutgoingFile>& files,
	const std::string& caption, int64_t replyTo = 0);
// Replaces a sent photo, video or file with `file`, keeping the message.
json EditMedia(int64_t chatId, int64_t messageId, const OutgoingFile& file,
	const std::string& caption);
// The same with a formatted caption (a formattedText).
json EditMediaFormatted(int64_t chatId, int64_t messageId, const OutgoingFile& file,
	const json& caption);
// The same with a formatted caption (a formattedText).
std::vector<json> SendFilesFormatted(int64_t chatId, const std::vector<OutgoingFile>& files,
	const json& caption, int64_t replyTo = 0);

} // namespace request

// Rate limit for typing notifications: true when one should be sent now.
class TypingThrottle {
public:
	bool ShouldSend(double now)
	{
		if (now - fLast < 5.0)
			return false;
		fLast = now;
		return true;
	}
	void Reset() { fLast = -1e9; }

private:
	double fLast = -1e9;
};

} // namespace pp
