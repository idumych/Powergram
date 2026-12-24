// SPDX-License-Identifier: GPL-3.0-or-later
// Host tests for the portable core: `make test`.
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <zlib.h>

#include "../src/core/AuthFlow.h"
#include "../src/core/ChatHistory.h"
#include "../src/core/ChatInfo.h"
#include "../src/core/ChatList.h"
#include "../src/core/Compose.h"
#include "../src/core/Contacts.h"
#include "../src/core/Files.h"
#include "../src/core/Kinetic.h"
#include "../src/core/Format.h"
#include "../src/core/IgnoreList.h"
#include "../src/core/Links.h"
#include "../src/core/Lottie.h"
#include "../src/core/Pinned.h"
#include "../src/core/VoiceNote.h"
#include "../src/core/Mentions.h"
#include "../src/core/Profile.h"
#include "../src/core/QrCode.h"
#include "../src/core/SecretChat.h"
#include "../src/core/Presence.h"
#include "../src/core/SendQueue.h"
#include "../src/core/Sponsored.h"
#include "../src/core/Stickers.h"
#include "../src/core/Mp4.h"
#include "../src/core/Contrast.h"
#include "../src/core/Webm.h"

using namespace pp;

static int sFailures = 0;

#define CHECK(cond) do { if (!(cond)) { \
	std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
	sFailures++; } } while (0)

static json
AuthUpdate(const json& state)
{
	return {{"@type", "updateAuthorizationState"}, {"authorization_state", state}};
}


static void
TestAuthFlow()
{
	TdParams params;
	params.databaseDir = "/tmp/db";
	params.testDc = true;
	AuthFlow flow(params);
	std::vector<json> out;

	// Unrelated objects are ignored.
	CHECK(!flow.Handle({{"@type", "updateOption"}}, out));

	// No API key yet: ask for it instead of sending parameters.
	CHECK(flow.Handle(AuthUpdate({{"@type", "authorizationStateWaitTdlibParameters"}}), out));
	CHECK(flow.State().step == AuthStep::NeedApiKey);
	CHECK(out.empty());

	json req = flow.SetApiKey(12345, "abcdef");
	CHECK(req["@type"] == "setTdlibParameters");
	CHECK(req["api_id"] == 12345);
	CHECK(req["use_test_dc"] == true);
	CHECK(req["database_directory"] == "/tmp/db");
	CHECK(AuthFlow::IsAuthReply(req));

	// With a key, parameters go out at once.
	AuthFlow keyed(flow.Params());
	keyed.Handle(AuthUpdate({{"@type", "authorizationStateWaitTdlibParameters"}}), out);
	CHECK(out.size() == 1 && out[0]["@type"] == "setTdlibParameters");
	CHECK(keyed.State().step == AuthStep::Starting);

	flow.Handle(AuthUpdate({{"@type", "authorizationStateWaitPhoneNumber"}}), out);
	CHECK(flow.State().step == AuthStep::Phone);
	CHECK(flow.PhoneRequest(" +99 966 2 1234 ")["phone_number"] == "+9996621234");

	flow.Handle(AuthUpdate({{"@type", "authorizationStateWaitCode"},
		{"code_info", {{"type", {{"@type", "authenticationCodeTypeSms"}, {"length", 5}}}}}}), out);
	CHECK(flow.State().step == AuthStep::Code);
	CHECK(flow.State().codeInfo == "by SMS");
	CHECK(flow.State().codeLength == 5);
	CHECK(flow.CodeRequest("22 222")["code"] == "22222");
	AuthFlow word(params);
	word.Handle(AuthUpdate({{"@type", "authorizationStateWaitCode"},
		{"code_info", {{"type", {{"@type", "authenticationCodeTypeSmsWord"}}}}}}), out);
	CHECK(word.CodeRequest(" plane ")["code"] == "plane");

	flow.Handle(AuthUpdate({{"@type", "authorizationStateWaitPassword"},
		{"password_hint", "cat"}}), out);
	CHECK(flow.State().step == AuthStep::Password);
	CHECK(flow.State().passwordHint == "cat");

	flow.Handle(AuthUpdate({{"@type", "authorizationStateWaitRegistration"}}), out);
	CHECK(flow.State().step == AuthStep::Registration);
	CHECK(flow.RegisterRequest("A", "B")["@type"] == "registerUser");

	flow.Handle(AuthUpdate({{"@type", "authorizationStateWaitOtherDeviceConfirmation"},
		{"link", "tg://login?token=x"}}), out);
	CHECK(flow.State().step == AuthStep::OtherDevice);
	CHECK(flow.State().link == "tg://login?token=x");

	flow.Handle(AuthUpdate({{"@type", "authorizationStateReady"}}), out);
	CHECK(flow.State().step == AuthStep::Ready);

	flow.Handle(AuthUpdate({{"@type", "authorizationStateSomethingNew"}}), out);
	CHECK(flow.State().step == AuthStep::Unsupported);
	CHECK(flow.State().tdType == "authorizationStateSomethingNew");

	CHECK(AuthFlow::ErrorText({{"@type", "error"}, {"code", 400},
		{"message", "PHONE_CODE_INVALID"}}).find("wrong") != std::string::npos);
	CHECK(AuthFlow::ErrorText({{"@type", "error"}, {"message", "WEIRD"}})
		== "Telegram reported an error: WEIRD");
	CHECK(AuthFlow::IsApiKeyError({{"@type", "error"}, {"message", "API_ID_INVALID"}}));
	CHECK(!AuthFlow::IsApiKeyError({{"@type", "error"}, {"message", "PHONE_CODE_INVALID"}}));
	CHECK(!AuthFlow::IsAuthReply({{"@type", "ok"}, {"@extra", "loadChats"}}));
	CHECK(NormalizePhone("+1 (555) 12-34") == "+15551234");
	CHECK(NormalizePhone("00+44") == "0044");
}


static json
NewChat(int64_t id, const char* title, const char* order, const json& lastMessage = nullptr)
{
	json chat = {{"id", id}, {"title", title}, {"unread_count", 0},
		{"positions", json::array()}, {"last_message", lastMessage}};
	if (order)
		chat["positions"].push_back({{"@type", "chatPosition"},
			{"list", {{"@type", "chatListMain"}}}, {"order", order}, {"is_pinned", false}});
	return {{"@type", "updateNewChat"}, {"chat", chat}};
}


static void
TestChatList()
{
	ChatList list;
	CHECK(list.Apply(NewChat(1, "Kevin", "100")));
	CHECK(list.Apply(NewChat(2, "Harold", "300", {{"id", 7}, {"date", 1700000000},
		{"is_outgoing", true}, {"content", {{"@type", "messageText"},
		{"text", {{"text", "this is the way!\nsecond line"}}}}}})));
	CHECK(!list.Apply(NewChat(3, "Archived", nullptr)));  // not in the main list
	CHECK(list.Apply(NewChat(4, "Quentin", "9223372036854775000")));  // > 2^53

	auto sorted = list.Sorted();
	CHECK(sorted.size() == 3);
	CHECK(sorted[0].id == 4 && sorted[1].id == 2 && sorted[2].id == 1);
	CHECK(sorted[1].lastText == "this is the way!");
	CHECK(sorted[1].lastSender == "You");
	CHECK(sorted[1].lastDate == 1700000000);

	// "Read" ticks only when the outbox has read up to our last message.
	CHECK(!list.Find(2)->outgoingRead);
	list.Apply({{"@type", "updateChatReadOutbox"}, {"chat_id", 2}, {"last_read_outbox_message_id", 5}});
	CHECK(!list.Find(2)->outgoingRead);
	list.Apply({{"@type", "updateChatReadOutbox"}, {"chat_id", 2}, {"last_read_outbox_message_id", 7}});
	CHECK(list.Find(2)->outgoingRead);
	list.Apply({{"@type", "updateChatLastMessage"}, {"chat_id", 2},
		{"last_message", {{"id", 6}, {"is_outgoing", true}}}});
	CHECK(list.Find(2)->outgoingRead);

	// A new message moves Kevin to the top.
	CHECK(list.Apply({{"@type", "updateChatLastMessage"}, {"chat_id", 1},
		{"last_message", {{"id", 9}, {"date", 1700000500}, {"is_outgoing", false},
			{"content", {{"@type", "messagePhoto"}, {"caption", {{"text", "Look"}}}}}}},
		{"positions", json::array({{{"@type", "chatPosition"}, {"list", {{"@type", "chatListMain"}}},
			{"order", "9223372036854775800"}, {"is_pinned", false}}})}}));
	sorted = list.Sorted();
	CHECK(sorted[0].id == 1);
	CHECK(sorted[0].lastText == "Photo, Look");

	// Order 0 removes a chat; other lists are ignored.
	// Other lists are tracked separately; the main list is unchanged.
	CHECK(list.Apply({{"@type", "updateChatPosition"}, {"chat_id", 2},
		{"position", {{"list", {{"@type", "chatListArchive"}}}, {"order", "0"}}}}));
	CHECK(list.Sorted().size() == 3);
	CHECK(list.Apply({{"@type", "updateChatPosition"}, {"chat_id", 2},
		{"position", {{"list", {{"@type", "chatListMain"}}}, {"order", "0"}, {"is_pinned", false}}}}));
	CHECK(list.Sorted().size() == 2);

	CHECK(list.Apply({{"@type", "updateChatReadInbox"}, {"chat_id", 1}, {"unread_count", 4}}));
	CHECK(list.Find(1)->unread == 4);
	CHECK(list.Apply({{"@type", "updateChatTitle"}, {"chat_id", 4}, {"title", "Q"}}));
	CHECK(list.Find(4)->title == "Q");
	CHECK(!list.Apply({{"@type", "updateChatTitle"}, {"chat_id", 99}, {"title", "?"}}));

	CHECK(ChatList::LoadRequest(50)["chat_list"]["@type"] == "chatListMain");

	CHECK(MessagePreview({{"@type", "messageSticker"}, {"sticker", {{"emoji", "😀"}}}}) == "😀 Sticker");
	CHECK(MessagePreview({{"@type", "messageUnheardOf"}}) == "Message");
	CHECK(Initials("Tyrone Ford") == "TF");
	CHECK(Initials("harold") == "H");
	CHECK(Initials("  Mr. Pengu the third") == "MP");
	CHECK(Initials("Бумажный самолётик") == "Бс");
	CHECK(Initials("") == "");
	CHECK(ToInt64(json("123")) == 123 && ToInt64(json(5)) == 5 && ToInt64(json(nullptr)) == 0);
}


// TDLib leaves out null fields; the real chat list crashed on an
// updateChatLastMessage without "last_message".
static void
TestMissingFields()
{
	ChatList list;
	CHECK(list.Apply(NewChat(5, "Mike", "500", {{"id", 1}, {"date", 1},
		{"is_outgoing", false}, {"content", {{"@type", "messageText"},
		{"text", {{"text", "hi"}}}}}})));
	CHECK(list.Apply({{"@type", "updateChatLastMessage"}, {"chat_id", 5},
		{"positions", json::array()}}));
	CHECK(list.Find(5)->lastText.empty());
	CHECK(list.Find(5)->lastDate == 0);

	// A chat with neither positions nor last message.
	CHECK(!list.Apply({{"@type", "updateNewChat"}, {"chat", {{"id", 6}, {"title", "Bare"}}}}));
	CHECK(list.Find(6) != nullptr);
	// No chat at all, or no id.
	CHECK(!list.Apply({{"@type", "updateNewChat"}}));
	CHECK(!list.Apply({{"@type", "updateNewChat"}, {"chat", {{"title", "x"}}}}));

	// Every update type, with nothing in it, with wrong types, and for a
	// known chat: must not crash or throw.
	const char* types[] = {"updateNewChat", "updateChatTitle", "updateChatPosition",
		"updateChatLastMessage", "updateChatReadInbox", "updateChatReadOutbox",
		"updateChatUnreadMentionCount", "updateAuthorizationState"};
	for (const char* type : types) {
		json bodies[] = {
			{{"@type", type}},
			{{"@type", type}, {"chat_id", 5}},
			{{"@type", type}, {"chat_id", 5}, {"position", nullptr},
				{"positions", "x"}, {"last_message", 3}, {"title", 7},
				{"unread_count", "lots"}, {"chat", json::array()},
				{"authorization_state", nullptr}},
			{{"@type", type}, {"chat_id", "5"}, {"position", {{"list", 1}}},
				{"last_message", {{"content", nullptr}, {"date", "soon"}}}},
		};
		for (const json& body : bodies) {
			try {
				list.Apply(body);
				AuthFlow flow(TdParams{});
				std::vector<json> out;
				flow.Handle(body, out);
			} catch (const std::exception& e) {
				std::fprintf(stderr, "%s threw: %s\n", body.dump().c_str(), e.what());
				sFailures++;
			}
		}
	}

	AuthFlow flow(TdParams{});
	std::vector<json> out;
	flow.Handle(AuthUpdate({{"@type", "authorizationStateWaitCode"}}), out);
	CHECK(flow.State().step == AuthStep::Code);
	CHECK(flow.State().codeLength == 0);
	CHECK(AuthFlow::ErrorText(json()) == "Telegram reported an error.");
	CHECK(MessagePreview(json()) == "Message");
	CHECK(MessagePreview({{"@type", "messageText"}}) == "");
	CHECK(MessagePreview({{"@type", "messagePhoto"}, {"caption", nullptr}}) == "Photo");
}


static void
TestSendQueue()
{
	SendQueue q(2, 0.1);
	q.Push({{"@type", "getChatHistory"}});
	q.Push({{"@type", "getChatHistory"}});
	q.Push({{"@type", "getChatHistory"}});

	// One paced request per gap, and never more than two in flight.
	auto out = q.Take(0.0);
	CHECK(out.size() == 1);
	CHECK(Str(out[0], "@extra") == "q1");
	CHECK(q.Take(0.05).empty());
	CHECK(q.Take(0.1).size() == 1);
	CHECK(q.InFlight() == 2);
	CHECK(q.Take(0.5).empty());  // full
	q.OnObject({{"@type", "messages"}, {"@extra", "q1"}}, 0.5);
	CHECK(q.InFlight() == 1);
	CHECK(q.Take(0.5).size() == 1);

	// Urgent requests jump the queue; close passes even a full queue.
	q.Push({{"@type", "getChatHistory"}});
	q.Push({{"@type", "close"}}, true);
	out = q.Take(0.6);
	CHECK(out.size() == 1 && Type(out[0]) == "close");

	// A flood error stops everything but close/logOut for that long.
	q.OnObject({{"@type", "error"}, {"code", 429},
		{"message", "Too Many Requests: retry after 9"}, {"@extra", "q2"}}, 1.0);
	CHECK(q.PausedUntil() == 10.0);
	// One method's hours-long wait doesn't stop everything for hours.
	SendQueue flood(2, 0);
	flood.OnObject({{"@type", "error"}, {"code", 429},
		{"message", "Too Many Requests: retry after 20000"}, {"@extra", "q1"}}, 1.0);
	CHECK(flood.PausedUntil() == 1.0 + SendQueue::kMaxPause);
	q.OnObject({{"@type", "ok"}, {"@extra", "q3"}}, 1.0);
	CHECK(q.InFlight() == 0);
	CHECK(q.Take(5.0).empty());
	q.Push({{"@type", "logOut"}}, true);
	out = q.Take(5.0);
	CHECK(out.size() == 1 && Type(out[0]) == "logOut");
	CHECK(q.Take(10.0).size() == 1);  // the waiting history request

	CHECK(SendQueue::RetryAfter({{"@type", "error"}, {"message", "FLOOD_WAIT_30"}}) == 30);
	CHECK(SendQueue::RetryAfter({{"@type", "error"}, {"code", 429}, {"message", "?"}}) == 5);
	CHECK(SendQueue::RetryAfter({{"@type", "error"}, {"code", 400}, {"message", "X"}}) == -1);
	CHECK(SendQueue::RetryAfter({{"@type", "ok"}}) == -1);

	// Existing @extra is kept (the login flow routes replies by it).
	SendQueue keep(4, 0);
	keep.Push({{"@type", "checkAuthenticationCode"}, {"@extra", "auth"}});
	CHECK(Str(keep.Take(0)[0], "@extra") == "auth");
}


static json
Msg(int64_t chat, int64_t id, const char* text, bool outgoing = false, int64_t user = 7)
{
	return {{"@type", "message"}, {"id", id}, {"chat_id", chat},
		{"sender_id", {{"@type", "messageSenderUser"}, {"user_id", user}}},
		{"is_outgoing", outgoing}, {"date", 100 + id},
		{"content", {{"@type", "messageText"}, {"text", {{"text", text}}}}}};
}


static void
TestForumTopics()
{
	// A topic's history only takes that topic's new messages.
	ChatHistory h(42, 5);
	json inTopic = Msg(42, 1, "here");
	inTopic["topic_id"] = {{"@type", "messageTopicForum"}, {"forum_topic_id", 5}};
	json elsewhere = Msg(42, 2, "there");
	elsewhere["topic_id"] = {{"@type", "messageTopicForum"}, {"forum_topic_id", 6}};
	CHECK(h.Apply({{"@type", "updateNewMessage"}, {"message", inTopic}}));
	CHECK(!h.Apply({{"@type", "updateNewMessage"}, {"message", elsewhere}}));
	CHECK(ChatHistory(42).Apply({{"@type", "updateNewMessage"}, {"message", elsewhere}}));

	json history = request::History(42, 0, 40);
	request::InTopic(history, 0);
	CHECK(history["@type"] == "getChatHistory");
	request::InTopic(history, 5);
	CHECK(history["@type"] == "getForumTopicHistory" && history["forum_topic_id"] == 5);
	CHECK(!history.contains("only_local") && history["@extra"] == "history:42:5");
	json send = request::SendText(42, "hi");
	request::InTopic(send, 5);
	CHECK(send["topic_id"]["forum_topic_id"] == 5);
	json other = request::OpenChat(42);
	request::InTopic(other, 5);
	CHECK(!other.contains("topic_id"));

	auto topics = ParseTopics({{"@type", "forumTopics"}, {"topics", json::array({
		{{"info", {{"forum_topic_id", 1}, {"name", "General"}}}, {"unread_count", 3}},
		{{"info", {{"forum_topic_id", 7}, {"name", "Bugs"}}}}})}});
	CHECK(topics.size() == 2 && topics[0].name == "General" && topics[0].unread == 3);
	CHECK(topics[1].id == 7 && topics[1].unread == 0);
	CHECK(ParseTopics({{"@type", "error"}}).empty());

	Topic closed = ParseTopics({{"topics", json::array({{{"info", {{"forum_topic_id", 3},
		{"is_closed", true}, {"icon", {{"color", 0x6FB9F0}}}}},
		{"last_read_inbox_message_id", 10}, {"last_message", {{"id", 12}}}}})}})[0];
	CHECK(closed.closed && closed.color == 0x6FB9F0);
	CHECK(closed.lastReadInbox == 10 && closed.lastMessageId == 12);
	// Icons are custom emoji, whose ids TDLib sends as strings.
	Topic icon = ParseTopic({{"info", {{"forum_topic_id", 4}, {"name", "Pics"},
		{"icon", {{"color", 0xFFD67E}, {"custom_emoji_id", "5312536423851630001"}}}}},
		{"unread_count", 2}});
	CHECK(icon.customEmojiId == 5312536423851630001LL && icon.unread == 2);
	CHECK(request::TopicIcons({icon.customEmojiId})["custom_emoji_ids"][0]
		== 5312536423851630001LL);
	CHECK(request::GetTopic(42, 4)["@extra"] == "topic:42:4");
}


static void
TestTopicUnread()
{
	auto inTopic = [](int64_t id, int32_t topic, bool outgoing, bool mention) {
		json m = Msg(42, id, "hi");
		m["topic_id"] = {{"@type", "messageTopicForum"}, {"forum_topic_id", topic}};
		m["is_outgoing"] = outgoing;
		m["contains_unread_mention"] = mention;
		return json{{"@type", "updateNewMessage"}, {"message", m}};
	};
	TopicList list(42);
	std::vector<int32_t> ask;
	CHECK(list.Empty());
	list.Set(ParseTopic({{"info", {{"forum_topic_id", 5}, {"name", "Bugs"}}},
		{"unread_count", 2}, {"unread_mention_count", 1},
		{"last_read_inbox_message_id", 10}, {"last_message", {{"id", 12}}}}));
	const Topic* bugs = list.Find(5);
	CHECK(bugs != nullptr && bugs->unread == 2 && bugs->mentions == 1);

	// New messages count; ours and other chats' don't.
	CHECK(list.Apply(inTopic(13, 5, false, false), ask) && ask.empty());
	CHECK(list.Apply(inTopic(14, 5, false, true), ask));
	CHECK(list.Apply(inTopic(15, 5, true, false), ask));
	json elsewhere = inTopic(16, 5, false, false);
	elsewhere["message"]["chat_id"] = 43;
	CHECK(!list.Apply(elsewhere, ask));
	bugs = list.Find(5);
	CHECK(bugs->unread == 4 && bugs->mentions == 2 && bugs->lastMessageId == 15);
	CHECK(list.TotalUnread() == 4 && list.TotalMentions() == 2);

	// One being sent has a temporary id; its real one comes later.
	json sending = inTopic(1000, 5, true, false);
	sending["message"]["sending_state"] = {{"@type", "messageSendingStatePending"}};
	CHECK(list.Apply(sending, ask) && list.Find(5)->lastMessageId == 15);
	json sent = inTopic(17, 5, true, false);
	sent["@type"] = "updateMessageSendSucceeded";
	CHECK(list.Apply(sent, ask) && list.Find(5)->lastMessageId == 17
		&& list.Find(5)->unread == 4);

	// Read part of the way: the count isn't sent, so ask for the topic.
	CHECK(list.Apply({{"@type", "updateForumTopic"}, {"chat_id", 42}, {"forum_topic_id", 5},
		{"last_read_inbox_message_id", 13}, {"unread_mention_count", 1}}, ask));
	CHECK(ask == std::vector<int32_t>{5} && list.Find(5)->mentions == 1);
	ask.clear();
	// Read to the end (in the open topic, say): none left, no need to ask.
	CHECK(list.Apply({{"@type", "updateForumTopic"}, {"chat_id", 42}, {"forum_topic_id", 5},
		{"last_read_inbox_message_id", 17}, {"unread_mention_count", 0}}, ask));
	CHECK(ask.empty() && list.Find(5)->unread == 0 && list.TotalMentions() == 0);
	// Older messages arriving late, already read, don't count.
	CHECK(list.Apply(inTopic(11, 5, false, false), ask) && list.Find(5)->unread == 0);

	// Topics not listed yet are asked for; new ones from their info.
	CHECK(!list.Apply(inTopic(20, 9, false, false), ask) && ask == std::vector<int32_t>{9});
	ask.clear();
	CHECK(list.Apply({{"@type", "updateForumTopicInfo"}, {"info", {{"chat_id", 42},
		{"forum_topic_id", 9}, {"name", "New"}}}}, ask));
	CHECK(list.Find(9) != nullptr && list.Find(9)->name == "New" && list.Topics().size() == 2);
	// Renamed: the counts stay.
	list.Set(ParseTopic({{"info", {{"forum_topic_id", 9}, {"name", "New"}}},
		{"unread_count", 3}}));
	CHECK(list.Apply({{"@type", "updateForumTopicInfo"}, {"info", {{"chat_id", 42},
		{"forum_topic_id", 9}, {"name", "Renamed"}}}}, ask));
	CHECK(list.Find(9)->name == "Renamed" && list.Find(9)->unread == 3);
	CHECK(list.TotalUnread() == 3);

	list.Reset(43);
	CHECK(list.Empty() && list.ChatId() == 43);
	CHECK(!TopicList().Apply(inTopic(1, 5, false, false), ask));

	CHECK(TopicLabel("Bugs", false, 0, 0) == "Bugs");
	CHECK(TopicLabel("Bugs", false, 3, 0) == "Bugs (3)");
	CHECK(TopicLabel("Bugs", true, 3, 1) == "Bugs (closed) (3) @");

	// Pages: the next one from the reply's offsets, none after the last.
	json page = {{"topics", json::array({json::object()})}, {"next_offset_date", 50},
		{"next_offset_message_id", 60}, {"next_offset_forum_topic_id", 7}};
	json more = request::MoreForumTopics(42, page);
	CHECK(more["offset_date"] == 50 && more["offset_message_id"] == 60
		&& more["offset_forum_topic_id"] == 7 && more["@extra"] == "topics:42");
	page["next_offset_date"] = 0;
	CHECK(request::MoreForumTopics(42, page).is_null());
	CHECK(request::MoreForumTopics(42, {{"topics", json::array()}}).is_null());

	json typing = request::Typing(42, true);
	request::InTopic(typing, 5);
	CHECK(typing["topic_id"]["forum_topic_id"] == 5);
	CHECK(request::CloseTopic(42, 5, true)["is_closed"] == true);
	CHECK(request::RenameTopic(42, 5, "New")["name"] == "New");

	// Typing in a topic shows in that topic and in All messages only.
	Presence presence;
	presence.Apply({{"@type", "updateChatAction"}, {"chat_id", 42},
		{"topic_id", {{"@type", "messageTopicForum"}, {"forum_topic_id", 5}}},
		{"sender_id", {{"@type", "messageSenderUser"}, {"user_id", 7}}},
		{"action", {{"@type", "chatActionTyping"}}}}, 100);
	CHECK(presence.Actions(42, 100).size() == 1);
	CHECK(presence.Actions(42, 100, 5).size() == 1);
	CHECK(presence.Actions(42, 100, 6).empty());
}


static void
TestChatHistory()
{
	ChatHistory h(42);
	// History replies may hold nulls and other chats' messages.
	CHECK(h.AddHistory({{"@type", "messages"}, {"messages",
		json::array({Msg(42, 3, "three"), nullptr, Msg(42, 1, "one\ntwo lines"),
			Msg(99, 2, "other chat")})}}) == 2);
	auto sorted = h.Sorted();
	CHECK(sorted.size() == 2 && sorted[0].id == 1 && sorted[1].id == 3);
	CHECK(sorted[0].text == "one\ntwo lines");
	CHECK(h.OldestId() == 1);

	CHECK(h.Apply({{"@type", "updateNewMessage"}, {"message", Msg(42, 5, "mine", true)}}));
	CHECK(!h.Apply({{"@type", "updateNewMessage"}, {"message", Msg(43, 6, "elsewhere")}}));

	// viewMessages only for incoming messages, each once.
	auto unviewed = h.TakeUnviewed();
	CHECK(unviewed.size() == 2 && unviewed[0] == 1 && unviewed[1] == 3);
	CHECK(h.TakeUnviewed().empty());
	h.Apply({{"@type", "updateNewMessage"}, {"message", Msg(42, 8, "new")}});
	CHECK(h.TakeUnviewed() == std::vector<int64_t>{8});

	// Self-destruct and deletions remove; cache eviction doesn't.
	CHECK(!h.Apply({{"@type", "updateDeleteMessages"}, {"chat_id", 42},
		{"message_ids", {3}}, {"is_permanent", false}, {"from_cache", true}}));
	CHECK(h.Apply({{"@type", "updateDeleteMessages"}, {"chat_id", 42},
		{"message_ids", {3}}, {"is_permanent", true}, {"from_cache", false}}));
	CHECK(h.Size() == 3);

	// A sent message swaps its temporary id for the real one.
	json pending = Msg(42, 1000, "sending", true);
	pending["sending_state"] = {{"@type", "messageSendingStatePending"}};
	h.Apply({{"@type", "updateNewMessage"}, {"message", pending}});
	CHECK(h.Sorted().back().pending);
	CHECK(h.Apply({{"@type", "updateMessageSendSucceeded"}, {"old_message_id", 1000},
		{"message", Msg(42, 9, "sending", true)}}));
	CHECK(h.Sorted().back().id == 9 && !h.Sorted().back().pending);

	CHECK(h.Apply({{"@type", "updateMessageContent"}, {"chat_id", 42}, {"message_id", 9},
		{"new_content", {{"@type", "messageText"}, {"text", {{"text", "edited"}}}}}}));
	CHECK(h.Apply({{"@type", "updateMessageEdited"}, {"chat_id", 42}, {"message_id", 9}}));
	CHECK(h.Sorted().back().text == "edited" && h.Sorted().back().edited);
	CHECK(h.Apply({{"@type", "updateChatReadOutbox"}, {"chat_id", 42},
		{"last_read_outbox_message_id", 9}}));
	CHECK(h.LastReadOutbox() == 9);

	Names names;
	CHECK(names.Apply({{"@type", "updateUser"}, {"user", {{"id", 7},
		{"first_name", "Tyrone"}, {"last_name", "Ford"}}}}));
	names.Apply({{"@type", "updateNewChat"}, {"chat", {{"id", -100}, {"title", "News"}}}});
	Message fromChat;
	fromChat.senderIsChat = true;
	fromChat.senderId = -100;
	CHECK(names.Sender(h.Sorted()[0]) == "Tyrone Ford");
	CHECK(names.Sender(fromChat) == "News");
	CHECK(names.User(12345).empty());

	CHECK(MessageText({{"@type", "messagePhoto"}, {"caption", {{"text", "Look"}}}}) == "Look");
	CHECK(request::SendText(42, "hi")["input_message_content"]["text"]["text"] == "hi");
	CHECK(request::Typing(42, false)["action"]["@type"] == "chatActionCancel");
	CHECK(request::Online(true)["value"]["value"] == true);
	CHECK(request::ViewMessages(42, {1, 2})["force_read"] == false);
	CHECK(request::History(42, 0, 30)["limit"] == 30);

	TypingThrottle typing;
	CHECK(typing.ShouldSend(0));
	CHECK(!typing.ShouldSend(4.9));
	CHECK(typing.ShouldSend(5.0));
}


static void
TestRepliesAndForwards()
{
	ChatHistory h(42);
	json reply = Msg(42, 10, "agreed");
	reply["reply_to"] = {{"@type", "messageReplyToMessage"}, {"chat_id", 42},
		{"message_id", 4}, {"quote", {{"text", {{"text", "the plan"}}}}}};
	json crossChat = Msg(42, 11, "see this");
	crossChat["reply_to"] = {{"@type", "messageReplyToMessage"}, {"chat_id", 77},
		{"message_id", 3}, {"content", {{"@type", "messageText"}, {"text", {{"text", "elsewhere"}}}}}};
	json forwarded = Msg(42, 12, "fwd");
	forwarded["forward_info"] = {{"origin", {{"@type", "messageOriginHiddenUser"},
		{"sender_name", "Anon"}}}};
	json fromChannel = Msg(42, 13, "news");
	fromChannel["forward_info"] = {{"origin", {{"@type", "messageOriginChannel"},
		{"chat_id", -100}, {"message_id", 5}}}};
	h.AddHistory({{"messages", json::array({Msg(42, 2, "old"), reply, crossChat,
		forwarded, fromChannel})}});

	const Message* r = h.Find(10);
	CHECK(r && r->replyToId == 4 && r->replyQuote == "the plan");
	CHECK(h.ReplyTarget(*r) == nullptr);
	CHECK(h.Find(11)->replyText == "elsewhere");

	// Only the same-chat target that isn't loaded is fetched, once.
	CHECK(h.TakeMissingReplies() == std::vector<int64_t>{4});
	CHECK(h.TakeMissingReplies().empty());
	h.AddReplyTargets({{"@type", "messages"}, {"messages",
		json::array({nullptr, Msg(42, 4, "the plan is good"), Msg(99, 4, "wrong chat")})}});
	h.AddReplyTargets(json());
	CHECK(h.ReplyTarget(*r) && h.ReplyTarget(*r)->text == "the plan is good");
	CHECK(h.Size() == 5);  // targets aren't shown as history

	Names names;
	names.Apply({{"@type", "updateNewChat"}, {"chat", {{"id", -100}, {"title", "News"}}}});
	CHECK(h.Find(12)->forwarded && names.ForwardOrigin(*h.Find(12)) == "Anon");
	CHECK(names.ForwardOrigin(*h.Find(13)) == "News");
	CHECK(!h.Find(2)->forwarded);

	json send = request::SendText(42, "hi", 10);
	CHECK(send["reply_to"]["message_id"] == 10);
	CHECK(!request::SendText(42, "hi").contains("reply_to"));
	CHECK(request::Delete(42, {1}, true)["revoke"] == true);
	CHECK(request::GetMessages(42, {4, 5}, "reply:42")["message_ids"].size() == 2);
	CHECK(request::EditText(42, 9, "x")["input_message_content"]["text"]["text"] == "x");
}


static void
TestNotifications()
{
	ChatList list;
	json chat = NewChat(1, "Friend", "100");
	chat["chat"]["type"] = {{"@type", "chatTypePrivate"}, {"user_id", 7}};
	list.Apply(chat);
	json group = NewChat(-2, "Group", "200");
	group["chat"]["type"] = {{"@type", "chatTypeSupergroup"}, {"is_channel", false}};
	group["chat"]["notification_settings"] = {{"use_default_mute_for", false}, {"mute_for", 3600}};
	list.Apply(group);
	json channel = NewChat(-3, "Channel", "300");
	channel["chat"]["type"] = {{"@type", "chatTypeSupergroup"}, {"is_channel", true}};
	list.Apply(channel);

	auto message = [](int64_t chat, int64_t date, bool out = false) {
		return json{{"chat_id", chat}, {"date", date}, {"is_outgoing", out}};
	};
	CHECK(list.ShouldNotify(message(1, 1000), 0, 1000));
	CHECK(!list.ShouldNotify(message(1, 1001), 0, 1001));   // within 3 s
	CHECK(list.ShouldNotify(message(1, 1004), 0, 1004));
	CHECK(!list.ShouldNotify(message(1, 1010, true), 0, 1010));  // ours
	CHECK(!list.ShouldNotify(message(1, 1020), 1, 1020));  // on screen
	CHECK(!list.ShouldNotify(message(1, 100), 0, 1030));   // replayed, old
	CHECK(!list.ShouldNotify(message(-2, 1040), 0, 1040)); // muted chat
	json mention = message(-2, 1041);
	mention["contains_unread_mention"] = true;
	CHECK(list.ShouldNotify(mention, 0, 1041));            // ...unless it names us
	CHECK(!list.ShouldNotify(message(55, 1040), 0, 1040)); // unknown chat

	// Channels muted by their scope, until a chat overrides it.
	CHECK(list.ShouldNotify(message(-3, 1050), 0, 1050));
	list.Apply({{"@type", "updateScopeNotificationSettings"},
		{"scope", {{"@type", "notificationSettingsScopeChannelChats"}}},
		{"notification_settings", {{"mute_for", 99999}, {"show_preview", false}}}});
	CHECK(list.IsMuted(-3) && !list.ShowsPreview(-3));
	CHECK(!list.IsMuted(1) && list.ShowsPreview(1));
	list.Apply({{"@type", "updateChatNotificationSettings"}, {"chat_id", -3},
		{"notification_settings", {{"use_default_mute_for", false}, {"mute_for", 0}}}});
	CHECK(!list.IsMuted(-3));
}


static json
File(int32_t id, const char* path = "", bool done = false, bool active = false)
{
	return {{"@type", "file"}, {"id", id}, {"local", {{"path", path},
		{"is_downloading_completed", done}, {"is_downloading_active", active},
		{"can_be_downloaded", true}}}};
}


static void
TestMedia()
{
	// A photo: blurred inline preview, the size nearest 480 px, the largest
	// for the viewer. "AAEC" is base64 for bytes 0 1 2.
	json photo = {{"minithumbnail", {{"width", 40}, {"height", 30}, {"data", "AAEC"}}},
		{"sizes", json::array({
			{{"type", "m"}, {"width", 320}, {"height", 240}, {"photo", File(1)}},
			{{"type", "x"}, {"width", 800}, {"height", 600}, {"photo", File(2)}},
			{{"type", "y"}, {"width", 1280}, {"height", 960}, {"photo", File(3)}}})}};
	Media m = PhotoMedia(photo);
	CHECK(m.kind == Media::kPhoto && m.fileId == 2 && m.fullFileId == 3);
	CHECK(m.width == 800 && m.height == 600);
	CHECK(m.minithumbnail == std::string("\x00\x01\x02", 3));
	CHECK(PhotoMedia(photo, 2000).fileId == 3);  // none big enough: largest
	CHECK(PhotoMedia(json()).fileId == 0);
	CHECK(DecodeBase64("aGVsbG8=") == "hello");

	json message = Msg(42, 1, "");
	message["content"] = {{"@type", "messagePhoto"}, {"photo", photo},
		{"caption", {{"text", "Look"}}}, {"has_spoiler", true}, {"is_secret", false}};
	Message parsed = ParseMessage(message);
	CHECK(parsed.text == "Look" && parsed.media.spoiler && parsed.media.fileId == 2);

	// Stickers: WebP shown as is; animated ones by an image thumbnail, or
	// by their emoji when the thumbnail is animated too.
	json webp = {{"emoji", "😀"}, {"width", 512}, {"height", 512},
		{"format", {{"@type", "stickerFormatWebp"}}}, {"sticker", File(10)},
		{"thumbnail", {{"format", {{"@type", "thumbnailFormatWebp"}}}, {"file", File(11)}}}};
	CHECK(StickerMedia(webp).fileId == 10);
	json tgs = webp;
	tgs["format"] = {{"@type", "stickerFormatTgs"}};
	CHECK(StickerMedia(tgs).fileId == 11);
	tgs["thumbnail"]["format"] = {{"@type", "thumbnailFormatTgs"}};
	CHECK(StickerMedia(tgs).fileId == 0 && StickerMedia(tgs).emoji == "😀");
	// … and the animation itself, to play once it's here.
	CHECK(StickerMedia(tgs).animationFileId == 10 && StickerMedia(tgs).animationFormat == Media::kTgs);
	json webm = webp;
	webm["format"] = {{"@type", "stickerFormatWebm"}};
	CHECK(StickerMedia(webm).animationFileId == 10 && StickerMedia(webm).animationFormat == Media::kWebm
		&& StickerMedia(webm).fileId == 11);
	CHECK(StickerMedia(webp).animationFileId == 0 && StickerMedia(webp).animationFormat == Media::kStill);
	message["content"] = {{"@type", "messageSticker"}, {"sticker", webp}};
	CHECK(ParseMessage(message).media.kind == Media::kSticker);
	CHECK(ParseMessage(message).text.empty());

	// Files: paths from messages and updates, a capped queue, most wanted first.
	FileStore files(2);
	auto done = files.Apply({{"@type", "updateNewMessage"}, {"message",
		{{"content", {{"photo", {{"sizes", json::array({{{"photo",
			File(5, "/tmp/5.jpg", true)}}})}}}}}}}});
	CHECK(done == std::vector<int32_t>{5} && files.Path(5) == "/tmp/5.jpg");
	files.Want(5, 10);   // already here: nothing to do
	files.Want(6, 1);
	files.Want(7, 20);
	files.Want(8, 5);
	auto requests = files.TakeDownloads();
	CHECK(requests.size() == 2);
	CHECK(requests[0]["file_id"] == 7 && requests[1]["file_id"] == 8);
	CHECK(files.TakeDownloads().empty());
	CHECK(files.Apply({{"@type", "updateFile"}, {"file", File(7, "", false, true)}}).empty());
	CHECK(files.Apply({{"@type", "updateFile"}, {"file", File(7, "/tmp/7", true)}})
		== std::vector<int32_t>{7});
	CHECK(files.Active() == 1);
	files.DownloadFailed(8);
	requests = files.TakeDownloads();
	CHECK(requests.size() == 1 && requests[0]["file_id"] == 6);
	// A message's older copy of the file doesn't free its slot…
	files.Apply({{"@type", "updateNewMessage"}, {"message",
		{{"content", {{"document", {{"document", File(6)}}}}}}}});
	CHECK(files.Active() == 1);
	// … a download that stopped (network error) does.
	files.Apply({{"@type", "updateFile"}, {"file", File(6)}});
	CHECK(files.Active() == 0);
	// A request dropped before it started (Settings stopped downloading it).
	files.Want(9, 3);
	files.Unwant(9);
	CHECK(!files.Downloading(9) && files.TakeDownloads().empty());
	CHECK(request::Download(1, 99)["priority"] == 32);
	CHECK(request::OpenContent(42, 1)["@type"] == "openMessageContent");
	json info = {{"reactions", {{"reactions", json::array({
		{{"type", {{"@type", "reactionTypeEmoji"}, {"emoji", "👍"}}}, {"total_count", 3}, {"is_chosen", true}},
		{{"type", {{"@type", "reactionTypeCustomEmoji"}, {"custom_emoji_id", 5}}}, {"total_count", 1}},
		{{"type", {{"@type", "reactionTypePaid"}}}, {"total_count", 9}}})}}}};
	auto reactions = ParseReactions(info);
	CHECK(reactions.size() == 1 && reactions[0].emoji == "👍" && reactions[0].count == 3 && reactions[0].chosen);
	CHECK(ParseReactions(json()).empty());
	json who = {{"reactions", {{"reactions", json::array({
		{{"type", {{"@type", "reactionTypeEmoji"}, {"emoji", "👍"}}}, {"total_count", 4},
			{"recent_sender_ids", json::array({
				{{"@type", "messageSenderUser"}, {"user_id", 7}},
				{{"@type", "messageSenderChat"}, {"chat_id", -100}},
				{{"@type", "messageSenderUser"}, {"user_id", 8}}})}}})}}}};
	Names reactors;
	reactors.Apply({{"@type", "updateUser"}, {"user", {{"id", 7},
		{"first_name", "Tyrone"}, {"last_name", "Ford"}}}});
	reactors.Apply({{"@type", "updateNewChat"}, {"chat", {{"id", -100}, {"title", "News"}}}});
	Reaction thumbs = ParseReactions(who)[0];
	CHECK((thumbs.recent == std::vector<int64_t>{7, -100, 8}));
	CHECK(reactors.Reactors(thumbs) == "Tyrone Ford, News and 2 others");  // 8 has no name
	thumbs.count = 3;
	CHECK(reactors.Reactors(thumbs) == "Tyrone Ford, News and 1 other");
	CHECK(reactors.Reactors(reactions[0]).empty());
	auto added = [](const char* emoji, json sender, bool mine = false) {
		return json{{"type", {{"@type", "reactionTypeEmoji"}, {"emoji", emoji}}},
			{"sender_id", sender}, {"is_outgoing", mine}};
	};
	json addedList = {{"@type", "addedReactions"}, {"total_count", 4}, {"reactions", json::array({
		added("👍", {{"@type", "messageSenderUser"}, {"user_id", 7}}),
		added("❤", {{"@type", "messageSenderChat"}, {"chat_id", -100}}),
		added("👍", {{"@type", "messageSenderUser"}, {"user_id", 99}}, true),
		added("👍", {{"@type", "messageSenderUser"}, {"user_id", 8}})})}};  // no name: left out
	CHECK((ParseAddedReactions(addedList, reactors)
		== std::vector<std::string>{"👍\tTyrone Ford", "❤\tNews", "👍\tYou"}));
	CHECK(ParseAddedReactions(json(), reactors).empty());
	CHECK(request::AddedReactions(42, 1, 100, "x")["reaction_type"].is_null());
	ChatHistory rh(42);
	rh.AddHistory({{"messages", json::array({Msg(42, 1, "hi")})}});
	CHECK(rh.Apply({{"@type", "updateMessageInteractionInfo"}, {"chat_id", 42}, {"message_id", 1},
		{"interaction_info", info}}));
	CHECK(rh.Find(1)->reactions.size() == 1);
	CHECK(request::React(42, 1, "👍", true)["@type"] == "addMessageReaction");
	CHECK(request::React(42, 1, "👍", false)["@type"] == "removeMessageReaction");
	CHECK(!request::React(42, 1, "👍", false).contains("is_big"));
	json search = request::SearchChat(42, "Suspend", 50);
	CHECK(search["query"] == "Suspend" && search["@extra"] == "search:42");
	CHECK(search["filter"]["@type"] == "searchMessagesFilterEmpty");
	CHECK((FoundIds({{"@type", "foundChatMessages"}, {"messages",
		json::array({Msg(42, 9, "a"), nullptr, Msg(42, 3, "b")})}}) == std::vector<int64_t>{9, 3}));
	CHECK(FoundIds(json()).empty());
	json fwd = request::Forward(7, 42, {1, 2});
	CHECK(fwd["chat_id"] == 7 && fwd["from_chat_id"] == 42 && fwd["message_ids"].size() == 2);
}


static void
TestVideosAvatarsSending()
{
	// Video: its JPEG thumbnail in the bubble, the video file to open.
	json video = {{"duration", 42}, {"width", 1280}, {"height", 720},
		{"minithumbnail", {{"width", 40}, {"height", 22}, {"data", "AAEC"}}},
		{"thumbnail", {{"format", {{"@type", "thumbnailFormatJpeg"}}},
			{"width", 320}, {"height", 180}, {"file", File(20)}}},
		{"video", File(21)}};
	json message = Msg(42, 1, "");
	message["content"] = {{"@type", "messageVideo"}, {"video", video},
		{"caption", {{"text", "Clip"}}}};
	Message m = ParseMessage(message);
	CHECK(m.media.kind == Media::kVideo && m.media.fileId == 20 && m.media.fullFileId == 21);
	CHECK(m.media.duration == 42 && m.media.width == 1280 && m.text == "Clip");

	// An MPEG-4 thumbnail can't be drawn: the inline preview stays.
	json gif = video;
	gif["thumbnail"]["format"] = {{"@type", "thumbnailFormatMpeg4"}};
	gif["animation"] = File(22);
	message["content"] = {{"@type", "messageAnimation"}, {"animation", gif}};
	m = ParseMessage(message);
	CHECK(m.media.kind == Media::kAnimation && m.media.fileId == 0);
	CHECK(m.media.fullFileId == 22 && !m.media.minithumbnail.empty());
	// The GIF itself plays in the bubble, like an animated sticker.
	CHECK(m.media.animationFileId == 22 && m.media.animationFormat == Media::kMp4);
	CHECK(VideoMedia(video, Media::kVideo, "video").animationFileId == 0);
	// How big the file to open is, so automatic downloads can skip the big
	// ones; TDLib's guess will do until it knows.
	json big = video;
	big["video"]["size"] = 5000;
	CHECK(VideoMedia(big, Media::kVideo, "video").fileSize == 5000);
	big["video"]["size"] = 0;
	big["video"]["expected_size"] = 4000;
	CHECK(VideoMedia(big, Media::kVideo, "video").fileSize == 4000);
	CHECK(VideoMedia(video, Media::kVideo, "video").fileSize == 0);  // not known yet
	json sized = {{"sizes", json::array({
		{{"type", "m"}, {"width", 320}, {"height", 240}, {"photo", File(1)}},
		{{"type", "y"}, {"width", 1280}, {"height", 960}, {"photo", File(2)}}})}};
	sized["sizes"][1]["photo"]["size"] = 7000;
	CHECK(PhotoMedia(sized).fileSize == 7000);  // the one the viewer opens

	json note = {{"duration", 9}, {"length", 384}, {"thumbnail",
		{{"format", {{"@type", "thumbnailFormatJpeg"}}}, {"file", File(23)}}}, {"video", File(24)}};
	message["content"] = {{"@type", "messageVideoNote"}, {"video_note", note}};
	m = ParseMessage(message);
	CHECK(m.media.kind == Media::kVideoNote && m.media.width == 384 && m.media.height == 384);

	// Documents and music: a card with the name and size, the caption as
	// text, and the file fetched only when asked for.
	json pdf = File(25);
	pdf["size"] = 1000;
	message["content"] = {{"@type", "messageDocument"}, {"document", {{"file_name", "notes.pdf"},
		{"mime_type", "application/pdf"}, {"document", pdf}}},
		{"caption", {{"text", "Read this"}}}};
	m = ParseMessage(message);
	CHECK(m.media.kind == Media::kDocument && m.text == "Read this");
	CHECK(m.media.fileId == 0 && m.media.fullFileId == 25 && m.media.fileName == "notes.pdf");
	CHECK(m.media.mimeType == "application/pdf" && m.media.fileSize == 1000);
	message["content"] = {{"@type", "messageAudio"}, {"audio", {{"file_name", "track01.mp3"},
		{"title", "Blue"}, {"performer", "Band"}, {"duration", 185}, {"audio", File(26)}}},
		{"caption", {{"text", ""}}}};
	m = ParseMessage(message);
	CHECK(m.media.kind == Media::kDocument && m.text.empty() && m.media.fullFileId == 26);
	CHECK(m.media.title == "Band \xE2\x80\x93 Blue" && m.media.fileName == "track01.mp3");
	CHECK(m.media.duration == 185);

	// Download progress, for the card.
	FileStore progress;
	progress.Want(25, 32);
	CHECK(progress.Downloading(25) && progress.TakeDownloads().size() == 1);
	json part = File(25, "", false, true);
	part["local"]["downloaded_size"] = 400;
	progress.Apply({{"@type", "updateFile"}, {"file", part}});
	CHECK(progress.Downloaded(25) == 400 && progress.Downloading(25));
	part = File(25, "/f/notes.pdf", true);
	part["local"]["downloaded_size"] = 1000;
	CHECK(progress.Apply({{"@type", "updateFile"}, {"file", part}}).size() == 1);
	CHECK(!progress.Downloading(25) && progress.Path(25) == "/f/notes.pdf");

	// Chat photos: the small file, its preview, and updates to both.
	ChatList list;
	json chat = NewChat(1, "Friend", "100");
	chat["chat"]["photo"] = {{"small", File(30)}, {"big", File(31)},
		{"minithumbnail", {{"data", "AAEC"}}}};
	list.Apply(chat);
	CHECK(list.Find(1)->photoFileId == 30 && list.Find(1)->photoPreview.size() == 3);
	CHECK(list.Apply({{"@type", "updateChatPhoto"}, {"chat_id", 1}, {"photo", nullptr}}));
	CHECK(list.Find(1)->photoFileId == 0);

	json photo = request::SendPhoto(42, "/boot/home/a.jpg", 800, 600, "Hi", 7);
	CHECK(photo["input_message_content"]["photo"]["photo"]["path"] == "/boot/home/a.jpg");
	CHECK(photo["input_message_content"]["photo"]["width"] == 800);
	CHECK(photo["input_message_content"]["caption"]["text"] == "Hi");
	CHECK(photo["reply_to"]["message_id"] == 7);
	json doc = request::SendDocument(42, "/boot/home/b.pdf", "");
	CHECK(doc["input_message_content"]["document"]["document"]["@type"] == "inputFileLocal");
	CHECK(!doc.contains("reply_to"));
}


static void
TestPhotosAndStickers()
{
	Names names;
	names.Apply({{"@type", "updateUser"}, {"user", {{"id", 7}, {"first_name", "Ann"},
		{"profile_photo", {{"small", File(40)}, {"minithumbnail", {{"data", "AAEC"}}}}}}}});
	names.Apply({{"@type", "updateUser"}, {"user", {{"id", 8}, {"first_name", "Bo"}}}});
	names.Apply({{"@type", "updateNewChat"}, {"chat", {{"id", -100}, {"title", "News"},
		{"photo", {{"small", File(41)}}}}}});
	Message fromUser;
	fromUser.senderId = 7;
	CHECK(names.SenderPhoto(fromUser).fileId == 40);
	CHECK(names.SenderPhoto(fromUser).preview.size() == 3);
	fromUser.senderId = 8;
	CHECK(names.SenderPhoto(fromUser).fileId == 0);  // no photo: initials
	Message fromChat;
	fromChat.senderIsChat = true;
	fromChat.senderId = -100;
	CHECK(names.SenderPhoto(fromChat).fileId == 41);
	names.Apply({{"@type", "updateChatPhoto"}, {"chat_id", -100}});
	CHECK(names.SenderPhoto(fromChat).fileId == 0);

	// Stickers: the thumbnail when drawable, the WebP itself, or nothing.
	json webp = {{"emoji", "😀"}, {"width", 512}, {"height", 512},
		{"format", {{"@type", "stickerFormatWebp"}}}, {"sticker", File(50)},
		{"thumbnail", {{"format", {{"@type", "thumbnailFormatWebp"}}}, {"file", File(51)}}}};
	json tgs = {{"emoji", "🎉"}, {"width", 512}, {"height", 512},
		{"format", {{"@type", "stickerFormatTgs"}}}, {"sticker", File(52)},
		{"thumbnail", {{"format", {{"@type", "thumbnailFormatTgs"}}}, {"file", File(53)}}}};
	json bare = webp;
	bare.erase("thumbnail");
	auto items = ParseStickers({{"@type", "stickers"}, {"stickers", json::array({webp, tgs, bare, json()})}});
	CHECK(items.size() == 3);
	CHECK(items[0].fileId == 50 && items[0].imageFileId == 51);
	CHECK(items[1].fileId == 52 && items[1].imageFileId == 0 && items[1].emoji == "🎉");
	CHECK(items[1].animationFormat == 1 && items[0].animationFormat == 0);
	CHECK(items[2].imageFileId == 50);

	auto sets = ParseStickerSets({{"@type", "stickerSets"}, {"sets", json::array({
		{{"id", "123456789012"}, {"title", "Cats"}, {"covers", json::array({webp})}},
		{{"id", 0}, {"title", "broken"}}})}});
	CHECK(sets.size() == 1 && sets[0].id == 123456789012LL && sets[0].title == "Cats");
	CHECK(sets[0].covers.size() == 1);
	CHECK(ParseStickerSets(json()).empty());

	json send = request::SendSticker(42, items[0], 9);
	CHECK(send["input_message_content"]["sticker"]["sticker"]["id"] == 50);
	CHECK(send["input_message_content"]["emoji"] == "😀");
	CHECK(send["reply_to"]["message_id"] == 9);
	CHECK(request::StickerSet(5)["@extra"] == "sticker_set:5");
	CHECK(request::InstalledStickerSets()["sticker_type"]["@type"] == "stickerTypeRegular");

	const auto& catalog = EmojiCatalog();
	CHECK(catalog.size() >= 6);
	size_t total = 0;
	for (const auto& category : catalog) {
		total += category.emoji.size();
		for (const std::string& e : category.emoji)
			CHECK((unsigned char)e[0] >= 0xC0);  // every entry is a non-ASCII character
	}
	CHECK(total > 400);
	CHECK(catalog[0].emoji[0] == "😀");
}


static void
TestFormatting()
{
	// "Hi 😀 bold link": the emoji is two UTF-16 units and four UTF-8 bytes.
	std::string text = "Hi \xF0\x9F\x98\x80 bold link";
	CHECK(Utf16ToUtf8(text, 3) == 3);
	CHECK(Utf16ToUtf8(text, 5) == 7);   // after the emoji
	CHECK(Utf16ToUtf8(text, 100) == (int32_t)text.size());
	json formatted = {{"text", text}, {"entities", json::array({
		{{"offset", 6}, {"length", 4}, {"type", {{"@type", "textEntityTypeBold"}}}},
		{{"offset", 11}, {"length", 4}, {"type", {{"@type", "textEntityTypeTextUrl"},
			{"url", "https://haiku-os.org"}}}},
		{{"offset", 0}, {"length", 2}, {"type", {{"@type", "textEntityTypeHashtag"}}}}})}};
	auto spans = ParseEntities(formatted);
	CHECK(spans.size() == 2);
	CHECK(spans[0].style == kBold && text.substr(spans[0].start, spans[0].length) == "bold");
	CHECK(spans[1].style == kLink && spans[1].url == "https://haiku-os.org");
	CHECK(text.substr(spans[1].start, spans[1].length) == "link");

	auto back = DecodeSpans(EncodeSpans(spans));
	CHECK(back.size() == 2 && back[1].url == "https://haiku-os.org" && back[0].length == 4);
	CHECK(DecodeSpans("").empty() && DecodeSpans("garbage\n").empty());

	auto links = FindLinks("see https://example.org/a. and www.haiku-os.org, (http://x.y)");
	CHECK(links.size() == 3);
	CHECK(links[0].url == "https://example.org/a");
	CHECK(links[1].url == "https://www.haiku-os.org");
	CHECK(links[2].url == "http://x.y");
	CHECK(FindLinks("nohttp here and shttp://x").empty());

	// Messages carry spans: entities, or links found in plain text.
	json message = Msg(42, 1, "");
	message["content"] = {{"@type", "messageText"}, {"text", formatted}};
	Message m = ParseMessage(message);
	CHECK(m.spans.size() == 2);
	message["content"] = {{"@type", "messageText"}, {"text", {{"text", "go to www.a.org now"}}}};
	m = ParseMessage(message);
	CHECK(m.spans.size() == 1 && m.spans[0].url == "https://www.a.org");
}


static void
TestPresence()
{
	Presence p;
	p.Apply({{"@type", "updateNewChat"}, {"chat", {{"id", 7},
		{"type", {{"@type", "chatTypePrivate"}, {"user_id", 70}}}}}}, 0);
	p.Apply({{"@type", "updateNewChat"}, {"chat", {{"id", -5},
		{"type", {{"@type", "chatTypeSupergroup"}, {"supergroup_id", 50}, {"is_channel", false}}}}}}, 0);
	p.Apply({{"@type", "updateNewChat"}, {"chat", {{"id", -6},
		{"type", {{"@type", "chatTypeBasicGroup"}, {"basic_group_id", 60}}}}}}, 0);
	CHECK(p.PrivateUser(7) == 70 && p.PrivateUser(-5) == 0);
	CHECK(p.MemberCount(-5) == 0);
	CHECK(p.Apply({{"@type", "updateSupergroup"}, {"supergroup", {{"id", 50}, {"member_count", 128}}}}, 0));
	p.Apply({{"@type", "updateBasicGroup"}, {"basic_group", {{"id", 60}, {"member_count", 3}}}}, 0);
	CHECK(p.MemberCount(-5) == 128 && p.MemberCount(-6) == 3 && !p.IsChannel(-5));

	p.Apply({{"@type", "updateUser"}, {"user", {{"id", 70},
		{"status", {{"@type", "userStatusOffline"}, {"was_online", 1000}}}}}}, 0);
	CHECK(p.Status(70).kind == UserStatus::kOffline && p.Status(70).time == 1000);
	p.Apply({{"@type", "updateUserStatus"}, {"user_id", 70},
		{"status", {{"@type", "userStatusOnline"}, {"expires", 2000}}}}, 0);
	CHECK(p.Status(70).kind == UserStatus::kOnline);
	CHECK(p.Status(99).kind == UserStatus::kUnknown);

	auto action = [](int64_t chat, int64_t user, const char* type) {
		return json{{"@type", "updateChatAction"}, {"chat_id", chat},
			{"sender_id", {{"@type", "messageSenderUser"}, {"user_id", user}}},
			{"action", {{"@type", type}}}};
	};
	p.Apply(action(7, 70, "chatActionTyping"), 100);
	std::map<int64_t, std::string> names = {{70, "Ann Example"}, {71, "Bo Sample"}, {72, "Cy"}};
	CHECK(ActionText(p.Actions(7, 103), names, true) == "typing…");
	CHECK(p.Actions(7, 107).empty());  // stale after 6 s
	p.Apply(action(-5, 70, "chatActionRecordingVoiceNote"), 200);
	CHECK(ActionText(p.Actions(-5, 201), names, false) == "Ann is recording a voice message…");
	p.Apply(action(-5, 71, "chatActionTyping"), 200);
	CHECK(ActionText(p.Actions(-5, 201), names, false).find(" and ") != std::string::npos);
	p.Apply(action(-5, 72, "chatActionTyping"), 200);
	CHECK(ActionText(p.Actions(-5, 201), names, false) == "3 people are typing…");
	p.Apply(action(-5, 72, "chatActionCancel"), 201);
	CHECK(p.Actions(-5, 201).size() == 2);
	CHECK(ActionText({}, names, false).empty());
}


static void
TestDrafts()
{
	ChatList list;
	json chat = NewChat(1, "Friend", "100");
	chat["chat"]["draft_message"] = {{"content", {{"@type", "draftMessageContentText"},
		{"text", {{"text", "half a thought"}}}}}};
	list.Apply(chat);
	CHECK(list.Find(1)->draft == "half a thought");
	CHECK(list.Apply({{"@type", "updateChatDraftMessage"}, {"chat_id", 1},
		{"positions", json::array()}}));
	CHECK(list.Find(1)->draft.empty());
	list.Apply({{"@type", "updateChatDraftMessage"}, {"chat_id", 1},
		{"draft_message", {{"content", {{"@type", "draftMessageContentVoiceNote"}}}}}});
	CHECK(list.Find(1)->draft.empty());  // voice drafts aren't text

	json save = ChatList::DraftRequest(1, "later");
	CHECK(save["draft_message"]["content"]["text"]["text"] == "later");
	CHECK(!ChatList::DraftRequest(1, "").contains("draft_message"));
	CHECK(request::SendText(1, "x")["input_message_content"]["clear_draft"] == true);
}


static void
TestUnreadAndNewer()
{
	ChatList list;
	json chat = NewChat(1, "Friend", "100", Msg(1, 50, "latest"));
	chat["chat"]["unread_count"] = 3;
	chat["chat"]["last_read_inbox_message_id"] = 47;
	list.Apply(chat);
	CHECK(list.Find(1)->lastMessageId == 50 && list.Find(1)->lastReadInbox == 47);
	list.Apply({{"@type", "updateChatReadInbox"}, {"chat_id", 1}, {"unread_count", 0},
		{"last_read_inbox_message_id", 50}});
	CHECK(list.Find(1)->lastReadInbox == 50);

	json around = request::HistoryAround(1, 47, 20, 39);
	CHECK(around["offset"] == -39 && around["limit"] == 60 && around["from_message_id"] == 47);
	CHECK(request::HistoryNewer(1, 47, 40)["limit"] == 41);

	// Away from the latest messages, new ones aren't added (no gaps).
	ChatHistory h(1);
	h.AddHistory({{"messages", json::array({Msg(1, 40, "a"), Msg(1, 41, "b")})}});
	CHECK(h.NewestId() == 41 && h.OldestId() == 40);
	h.SetAtLatest(false);
	CHECK(!h.Apply({{"@type", "updateNewMessage"}, {"message", Msg(1, 60, "far")}}));
	CHECK(!h.Apply({{"@type", "updateMessageSendSucceeded"}, {"old_message_id", 1000},
		{"message", Msg(1, 62, "sent", true)}}));
	CHECK(h.Size() == 2);
	h.SetAtLatest(true);
	CHECK(h.Apply({{"@type", "updateNewMessage"}, {"message", Msg(1, 61, "here")}}));
	CHECK(h.NewestId() == 61);
}


static void
TestLists()
{
	ChatList list;
	list.Apply(NewChat(1, "Main chat", "100"));
	list.Apply(NewChat(2, "Archived", nullptr));
	CHECK(list.Apply({{"@type", "updateChatPosition"}, {"chat_id", 2}, {"position",
		{{"list", {{"@type", "chatListArchive"}}}, {"order", "50"}, {"is_pinned", true}}}}));
	list.Apply({{"@type", "updateChatPosition"}, {"chat_id", 1}, {"position",
		{{"list", {{"@type", "chatListFolder"}, {"chat_folder_id", 3}}}, {"order", "10"}}}});
	CHECK(list.Sorted("main").size() == 1 && list.Sorted("main")[0].id == 1);
	CHECK(list.Sorted("archive").size() == 1 && list.Sorted("archive")[0].pinned);
	CHECK(list.Sorted("folder:3").size() == 1);
	CHECK(list.Find(2)->InList("archive") && !list.Find(2)->InList("main"));
	CHECK(ListKey({{"@type", "chatListFolder"}, {"chat_folder_id", 7}}) == "folder:7");
	CHECK(ListKey(json()).empty());

	CHECK(list.Apply({{"@type", "updateChatIsMarkedAsUnread"}, {"chat_id", 1},
		{"is_marked_as_unread", true}}));
	CHECK(list.Find(1)->markedUnread);

	CHECK(list.Apply({{"@type", "updateChatFolders"}, {"chat_folders", json::array({
		{{"id", 3}, {"name", {{"text", {{"text", "Work"}}}}}},
		{{"id", 5}, {"name", {{"text", {{"text", "Family"}}}}}}})}}));
	CHECK(list.Folders().size() == 2 && list.Folders()[1].name == "Family");
	CHECK(ChatList::LoadRequest(50, "archive")["chat_list"]["@type"] == "chatListArchive");
	CHECK(ChatList::LoadRequest(50)["chat_list"]["@type"] == "chatListMain");

	Chat c = *list.Find(1);
	c.lastMessageId = 9;
	auto read = ChatList::MarkReadRequests(c);
	CHECK(read.size() == 2 && read[0]["force_read"] == true && read[1]["is_marked_as_unread"] == false);
	// Mentions: cleared by Mark as read, and counted down as they're read.
	c.unreadMentions = 2;
	read = ChatList::MarkReadRequests(c);
	CHECK(read.size() == 3 && read[2]["@type"] == "readAllChatMentions");
	CHECK(list.Apply({{"@type", "updateChatUnreadMentionCount"}, {"chat_id", 1}, {"unread_mention_count", 2}}));
	CHECK(list.Find(1)->unreadMentions == 2);
	list.Apply({{"@type", "updateMessageMentionRead"}, {"chat_id", 1}, {"message_id", 5},
		{"unread_mention_count", 0}});
	CHECK(list.Find(1)->unreadMentions == 0);
	json mute = ChatList::MuteRequest(1, true);
	CHECK(mute["notification_settings"]["mute_for"] == 366 * 86400);
	CHECK(mute["notification_settings"]["use_default_sound"] == true);
	CHECK(ChatList::MuteRequest(1, false)["notification_settings"]["use_default_mute_for"] == true);
	CHECK(ChatList::PinRequest(1, "archive", true)["chat_list"]["@type"] == "chatListArchive");
	CHECK(ChatList::MoveRequest(1, "folder:3")["chat_list"]["chat_folder_id"] == 3);
	c.kind = Chat::kPrivate;
	CHECK(ChatList::DeleteRequests(c).size() == 1);
	c.kind = Chat::kGroup;
	auto leave = ChatList::DeleteRequests(c);
	CHECK(leave.size() == 2 && leave[0]["@type"] == "leaveChat");
}


static void
TestPollsPlaces()
{
	json poll = {{"@type", "messagePoll"}, {"poll", {{"question", {{"text", "Lunch?"}}},
		{"options", json::array({
			{{"text", {{"text", "Pizza"}}}, {"vote_percentage", 75}, {"is_chosen", true}},
			{{"text", {{"text", "Soup"}}}, {"vote_percentage", 25}}})},
		{"total_voter_count", 4}, {"can_see_results", true}}}};
	std::string text = MessageText(poll);
	CHECK(text.find("Poll: Lunch?") == 0);
	CHECK(text.find("Pizza \xE2\x80\x93 75% (your vote)") != std::string::npos);
	CHECK(text.find("4 votes") != std::string::npos);
	poll["poll"]["can_see_results"] = false;
	CHECK(MessageText(poll).find("%") == std::string::npos);
	CHECK(MessagePreview(poll) == "Poll: Lunch?");

	json location = {{"@type", "messageLocation"}, {"location", {{"latitude", 52.52}, {"longitude", 13.405}}}};
	text = MessageText(location);
	CHECK(text.find("Location: 52.52000, 13.40500") == 0);
	auto links = FindLinks(text);
	CHECK(links.size() == 1 && links[0].url.find("openstreetmap.org/?mlat=52.52000") != std::string::npos);
	json venue = {{"@type", "messageVenue"}, {"venue", {{"title", "Cafe"}, {"address", "Main St 1"},
		{"location", {{"latitude", 1.0}, {"longitude", 2.0}}}}}};
	CHECK(MessageText(venue).find("Place: Cafe\nMain St 1\nhttps://") == 0);
	json contact = {{"@type", "messageContact"}, {"contact", {{"first_name", "Ann"},
		{"last_name", "Example"}, {"phone_number", "+15550100"}}}};
	CHECK(MessageText(contact) == "Contact: Ann Example\n+15550100");
	CHECK(MessagePreview(contact) == "Contact: Ann");

	// The link in a location message is clickable.
	json message = Msg(42, 1, "");
	message["content"] = location;
	CHECK(ParseMessage(message).spans.size() == 1);
}


static void
TestVoice()
{
	// Levels 31 0 17 5 1 30 2 16, five bits each, low bits first.
	CHECK(UnpackWaveform(DecodeBase64("H8QSvIA=")) == std::string("\x1f\x00\x11\x05\x01\x1e\x02\x10", 8));
	CHECK(UnpackWaveform("").empty());

	json message = Msg(42, 1, "");
	message["content"] = {{"@type", "messageVoiceNote"},
		{"voice_note", {{"duration", 7}, {"waveform", "H8QSvIA="}, {"mime_type", "audio/ogg"},
			{"voice", File(77)}}},
		{"caption", {{"text", "listen"}}}};
	Message parsed = ParseMessage(message);
	CHECK(parsed.media.kind == Media::kVoice && parsed.media.duration == 7);
	CHECK(parsed.media.fullFileId == 77 && parsed.media.fileId == 0);
	CHECK(parsed.media.waveform.size() == 8 && parsed.text == "listen");
}


static void
TestChatInfo()
{
	// A supergroup asks for its info, members and photos; a channel
	// doesn't ask for members.
	std::vector<json> group = request::ChatInfo(-100, 0, 0, 55, false);
	CHECK(group.size() == 3 && group[0]["@type"] == "getSupergroupFullInfo"
		&& group[1]["@type"] == "getSupergroupMembers" && group[2]["@type"] == "searchChatMessages");
	CHECK(group[2]["filter"]["@type"] == "searchMessagesFilterPhoto");
	CHECK(group[1]["@extra"] == "info:-100");
	CHECK(request::ChatInfo(-100, 0, 0, 55, true).size() == 2);
	CHECK(request::ChatInfo(7, 7, 0, 0, false)[0]["@type"] == "getUserFullInfo");

	ChatInfo info;
	CHECK(info.Apply({{"@type", "userFullInfo"}, {"bio", {{"text", "Haiku fan"}}}}));
	CHECK(info.about == "Haiku fan");
	info.Apply({{"@type", "supergroupFullInfo"}, {"description", "Testers"}, {"member_count", 120}});
	CHECK(info.about == "Testers" && info.memberCount == 120);
	info.Apply({{"@type", "chatMembers"}, {"total_count", 118}, {"members", json::array({
		{{"member_id", {{"@type", "messageSenderUser"}, {"user_id", 5}}}},
		{{"member_id", {{"@type", "messageSenderChat"}, {"chat_id", -9}}}},
		{{"member_id", {{"@type", "messageSenderUser"}, {"user_id", 6}}}}})}});
	CHECK(info.members == std::vector<int64_t>({5, 6}) && info.memberCount == 120);
	info.Apply({{"@type", "basicGroupFullInfo"}, {"description", ""}, {"members", json::array({
		{{"member_id", {{"@type", "messageSenderUser"}, {"user_id", 8}}}}})}});
	CHECK(info.memberCount == 1 && info.members.size() == 1);

	json photo = {{"sizes", json::array({{{"type", "m"}, {"width", 320}, {"height", 240},
		{"photo", File(3)}}})}};
	json found = {{"@type", "foundChatMessages"}, {"messages", json::array({Msg(1, 1, "hi"), Msg(1, 2, "")})}};
	found["messages"][1]["content"] = {{"@type", "messagePhoto"}, {"photo", photo}};
	CHECK(info.Apply(found) && info.photos.size() == 1 && info.photos[0].id == 2);
	CHECK(!info.Apply({{"@type", "ok"}}));
}


static void
TestEmojiMessages()
{
	// One emoji on its own: a big emoji, no text; the chat list shows it.
	json content = {{"@type", "messageAnimatedEmoji"}, {"emoji", "\xF0\x9F\xA7\x90"},
		{"animated_emoji", {{"sticker", {{"emoji", "\xF0\x9F\xA7\x90"}}}}}};
	json message = Msg(42, 1, "");
	message["content"] = content;
	Message parsed = ParseMessage(message);
	CHECK(parsed.media.kind == Media::kSticker && parsed.media.bigEmoji);
	CHECK(parsed.media.emoji == "\xF0\x9F\xA7\x90" && parsed.text.empty());
	CHECK(parsed.media.fileId == 0);
	CHECK(MessagePreview(content) == "\xF0\x9F\xA7\x90");
	// With a still image Haiku can show, that instead (the emoji stays for
	// summaries).
	content["animated_emoji"]["sticker"] = {{"emoji", "\xF0\x9F\xA7\x90"}, {"width", 512},
		{"height", 512}, {"format", {{"@type", "stickerFormatWebp"}}}, {"sticker", File(31)}};
	message["content"] = content;
	parsed = ParseMessage(message);
	CHECK(parsed.media.fileId == 31 && parsed.media.bigEmoji && parsed.media.emoji == "\xF0\x9F\xA7\x90");

	CHECK(MessagePreview({{"@type", "messageDice"}, {"emoji", "\xF0\x9F\x8E\xAF"}, {"value", 6}})
		== "\xF0\x9F\x8E\xAF 6");
	CHECK(MessagePreview({{"@type", "messageChatChangeTitle"}, {"title", "Testers"}})
		== "changed the group name to \"Testers\"");
	CHECK(MessagePreview({{"@type", "messageChatDeleteMember"}}) == "left the group");
}


static void
TestLinks()
{
	// Which links TDLib looks at; the rest go to the browser.
	CHECK(IsTelegramLink("https://t.me/haiku_os"));
	CHECK(IsTelegramLink("http://www.telegram.me/+AbC"));
	CHECK(IsTelegramLink("t.me/joinchat/xyz"));
	CHECK(IsTelegramLink("tg://resolve?domain=durov"));
	CHECK(IsTelegramLink("HTTPS://T.ME"));
	CHECK(!IsTelegramLink("https://t.meadow.com/x"));
	CHECK(!IsTelegramLink("https://example.com/t.me/x"));
	CHECK(!IsTelegramLink("https://www.haiku-os.org"));
	CHECK(!IsTelegramLink("mailto:a@t.me"));

	// What people type in "Open username or link…".
	CHECK(NormalizeLink(" @haiku_os ") == "https://t.me/haiku_os");
	CHECK(NormalizeLink("haiku_os") == "https://t.me/haiku_os");
	CHECK(NormalizeLink("+AbC-d_9") == "https://t.me/+AbC-d_9");
	CHECK(NormalizeLink("t.me/haiku_os/12") == "https://t.me/haiku_os/12");
	CHECK(NormalizeLink("https://t.me/c/123/45") == "https://t.me/c/123/45");
	CHECK(NormalizeLink("tg://resolve?domain=x") == "tg://resolve?domain=x");
	CHECK(NormalizeLink("two words").empty() && NormalizeLink("@").empty()
		&& NormalizeLink("").empty() && NormalizeLink("+").empty());

	LinkAction a = ParseLinkType({{"@type", "internalLinkTypePublicChat"},
		{"chat_username", "haiku_os"}, {"draft_text", ""}, {"open_profile", false}});
	CHECK(a.kind == LinkAction::kPublicChat && a.value == "haiku_os");
	a = ParseLinkType({{"@type", "internalLinkTypeChatInvite"}, {"invite_link", "https://t.me/+AbC"}});
	CHECK(a.kind == LinkAction::kInvite && a.value == "https://t.me/+AbC");
	a = ParseLinkType({{"@type", "internalLinkTypeMessage"}, {"url", "tg://privatepost?channel=1&post=2"}});
	CHECK(a.kind == LinkAction::kMessage && a.value == "tg://privatepost?channel=1&post=2");
	CHECK(ParseLinkType({{"@type", "internalLinkTypeSettings"}}).kind == LinkAction::kBrowser);
	CHECK(MentionedUser("tg://user?id=777") == 777 && MentionedUser("https://t.me/x") == 0);

	// Mentions in messages are links into the app.
	json text = {{"text", "Ask @mira or Jonas"}, {"entities", json::array({
		{{"offset", 4}, {"length", 5}, {"type", {{"@type", "textEntityTypeMention"}}}},
		{{"offset", 13}, {"length", 5}, {"type", {{"@type", "textEntityTypeMentionName"},
			{"user_id", 31}}}}})}};
	std::vector<Span> spans = ParseEntities(text);
	CHECK(spans.size() == 2 && spans[0].style == kLink && spans[0].url == "https://t.me/mira");
	CHECK(spans[1].url == "tg://user?id=31" && spans[1].start == 13);

	// Invite links: the question, and the chat when it can be opened already.
	json info = {{"@type", "chatInviteLinkInfo"}, {"chat_id", 0}, {"accessible_for", 0},
		{"type", {{"@type", "inviteLinkChatTypeSupergroup"}}}, {"title", "Haiku app makers"},
		{"description", ""}, {"member_count", 1204}};
	CHECK(InviteQuestion(info) == "Join the group \xE2\x80\x9CHaiku app makers\xE2\x80\x9D?\n1,204 members");
	CHECK(InviteChat(info) == 0);
	info["chat_id"] = -1005;
	CHECK(InviteChat(info) == -1005);
	info["accessible_for"] = 300;  // a preview for a while: still join first
	CHECK(InviteChat(info) == 0);
	info["type"] = {{"@type", "inviteLinkChatTypeChannel"}};
	info["member_count"] = 1;
	CHECK(InviteQuestion(info) == "Join the channel \xE2\x80\x9CHaiku app makers\xE2\x80\x9D?\n1 subscriber");

	json join = request::JoinByInvite("https://t.me/+AbC", "join");
	CHECK(join["@type"] == "joinChatByInviteLink" && join["invite_link"] == "https://t.me/+AbC");
	CHECK(request::SearchPublicChat("mira", "x")["username"] == "mira");
	CHECK(request::CreatePrivateChat(31, "x")["user_id"] == 31);

	// Joining: offered in groups and channels we aren't in.
	Presence presence;
	json chat = NewChat(-1005, "Haiku app makers", "");
	chat["chat"]["type"] = {{"@type", "chatTypeSupergroup"}, {"supergroup_id", 5}, {"is_channel", false}};
	presence.Apply(chat, 0);
	CHECK(!presence.CanJoin(-1005));  // not known yet: don't offer
	presence.Apply({{"@type", "updateSupergroup"}, {"supergroup", {{"id", 5}, {"member_count", 9},
		{"status", {{"@type", "chatMemberStatusLeft"}}}}}}, 0);
	CHECK(presence.CanJoin(-1005));
	presence.Apply({{"@type", "updateSupergroup"}, {"supergroup", {{"id", 5}, {"member_count", 10},
		{"status", {{"@type", "chatMemberStatusMember"}}}}}}, 0);
	CHECK(!presence.CanJoin(-1005));
	presence.Apply({{"@type", "updateSupergroup"}, {"supergroup", {{"id", 5},
		{"status", {{"@type", "chatMemberStatusCreator"}, {"is_member", false}}}}}}, 0);
	CHECK(presence.CanJoin(-1005));
	CHECK(!presence.CanJoin(42));  // private chats never
}


static void
TestPinned()
{
	// The newest first, the bar's place kept across refreshes, and which
	// updates mean fetching the list again.
	PinnedMessages pinned(42);
	CHECK(pinned.Shown() == nullptr);
	json found = {{"@type", "foundChatMessages"}, {"messages", json::array({
		Msg(42, 5, "Rules"), Msg(42, 9, "Meetup on Friday"), Msg(42, 7, "Wiki")})}};
	for (json& m : found["messages"])
		m["is_pinned"] = true;
	pinned.SetFound(found);
	CHECK(pinned.List().size() == 3 && pinned.Shown()->id == 9 && pinned.Shown()->pinned);
	pinned.Next();
	CHECK(pinned.Shown()->id == 7 && pinned.ShownIndex() == 1);
	pinned.SetFound(found);
	CHECK(pinned.Shown()->id == 7);  // still the same one
	pinned.Next();
	pinned.Next();
	CHECK(pinned.Shown()->id == 9);  // round again
	found["messages"].erase(0);      // 5 unpinned
	pinned.SetFound(found);
	CHECK(pinned.List().size() == 2 && pinned.Shown()->id == 9);

	CHECK(pinned.Affects({{"@type", "updateMessageIsPinned"}, {"chat_id", 42},
		{"message_id", 3}, {"is_pinned", true}}));
	CHECK(!pinned.Affects({{"@type", "updateMessageIsPinned"}, {"chat_id", 43},
		{"message_id", 3}, {"is_pinned", true}}));
	CHECK(pinned.Affects({{"@type", "updateMessageContent"}, {"chat_id", 42}, {"message_id", 9}}));
	CHECK(!pinned.Affects({{"@type", "updateMessageContent"}, {"chat_id", 42}, {"message_id", 8}}));
	CHECK(pinned.Affects({{"@type", "updateDeleteMessages"}, {"chat_id", 42},
		{"message_ids", {3, 7}}, {"is_permanent", true}}));
	CHECK(!pinned.Affects({{"@type", "updateDeleteMessages"}, {"chat_id", 42},
		{"message_ids", {7}}, {"is_permanent", false}, {"from_cache", true}}));

	json pin = request::Pin(42, 9, true);
	CHECK(pin["@type"] == "pinChatMessage" && pin["message_id"] == 9);
	CHECK(request::Pin(42, 9, false)["@type"] == "unpinChatMessage");
	CHECK(request::Pinned(42)["filter"]["@type"] == "searchMessagesFilterPinned");
	CHECK(request::Pinned(42)["@extra"] == "pinned:42");

	// Messages keep their pinned state.
	ChatHistory history(42);
	json m = Msg(42, 9, "Meetup");
	history.AddHistory({{"messages", json::array({m})}});
	CHECK(!history.Find(9)->pinned);
	history.Apply({{"@type", "updateMessageIsPinned"}, {"chat_id", 42}, {"message_id", 9},
		{"is_pinned", true}});
	CHECK(history.Find(9)->pinned);
}


static void
TestSponsored()
{
	// A channel's sponsored message as getChatSponsoredMessages gives it.
	json reply = {{"@type", "sponsoredMessages"}, {"messages_between", 0},
		{"messages", json::array({{{"@type", "sponsoredMessage"}, {"message_id", -1048576},
			{"is_recommended", false}, {"can_be_reported", true},
			{"content", {{"@type", "messageText"}, {"text", {{"@type", "formattedText"},
				{"text", "Fast builds. See example.com"}, {"entities", {
					{{"@type", "textEntity"}, {"offset", 0}, {"length", 4},
					{"type", {{"@type", "textEntityTypeBold"}}}}}}}}}},
			{"sponsor", {{"@type", "advertisementSponsor"}, {"url", "https://example.com/x"},
				{"info", "Example Ltd, example.com"}}},
			{"title", "Example Builds"}, {"button_text", "Open link"},
			{"accent_color_id", 3}, {"background_custom_emoji_id", "0"},
			{"additional_info", "Ad by Example"}}})}};

	SponsoredMessages ads(-1003);
	CHECK(ads.Shown() == nullptr);
	ads.Set(reply);
	const SponsoredMessage* ad = ads.Shown();
	CHECK(ad != nullptr && ad->message.id == -1048576);
	CHECK(ad->message.text == "Fast builds. See example.com");
	CHECK(!ad->message.spans.empty());  // the bold word, at least
	CHECK(std::string(ad->Label()) == "Sponsored" && ad->canReport);
	CHECK(ad->title == "Example Builds" && ad->buttonText == "Open link");
	CHECK(ad->url == "https://example.com/x");
	CHECK(ad->AboutText() == "Example Ltd, example.com\n\nAd by Example");
	CHECK(ads.Find(-1048576) == ad && ads.Find(5) == nullptr);

	// A view is reported once, and only for a message that's there.
	CHECK(ads.MarkViewed(-1048576));
	CHECK(!ads.MarkViewed(-1048576));
	// The ads asked for again (the channel reopened) keep what was viewed.
	SponsoredMessages again = ads;
	again.Set({{"@type", "sponsoredMessages"}, {"messages", json::array()}});
	CHECK(!again.MarkViewed(-1048576));
	CHECK(!ads.MarkViewed(5));
	ads.Remove(-1048576);
	CHECK(ads.Shown() == nullptr);

	reply["messages"][0]["is_recommended"] = true;
	reply["messages"][0].erase("additional_info");
	ads.Set(reply);
	CHECK(std::string(ads.Shown()->Label()) == "Recommended");
	CHECK(ads.Shown()->AboutText() == "Example Ltd, example.com");
	ads.Set({{"@type", "sponsoredMessages"}, {"messages", json::array()}});
	CHECK(ads.Shown() == nullptr);

	// Telegram's own sites open straight away; anything else asks first.
	for (const char* url : {"https://t.me/durov", "tg://resolve?domain=x",
			"https://telegram.org/blog", "http://www.telegram.me", "https://telegra.ph/a",
			"https://te.legra.ph/a", "https://graph.org/x", "https://fragment.com/",
			"https://telesco.pe/x", "https://TELEGRAM.DOG", "https://a.b.t.me:443/x",
			"https://t.me./x", "https://user@t.me/x"})
		CHECK(OpensWithoutConfirming(url));
	for (const char* url : {"https://example.com", "https://t.me.example.com/",
			"https://nott.me/x", "https://example.com/t.me", "https://example.com?u=t.me",
			"https://t.me@example.com/", "ftp://t.me/x", "t.me/x", "",
			"https://fragment.com.evil.org"})
		CHECK(!OpensWithoutConfirming(url));
	// What browsers read differently before the first "/" asks too: a
	// backslash (read as "/"), whitespace, control characters, and anything
	// but letters, digits, dots and dashes in the host.
	for (const char* url : {"https://evil.com\\@t.me/x", "https://evil.com\\.t.me/",
			"https://t.me\\@evil.com", "https://evil.com t.me/", "https://evil.com\tt.me/",
			"https://evil.com\nt.me/", "https://evil.com\x7f@t.me/",
			"https://t\xC3\xA9.me/", "https://t_me.t.me/", "https://xn--t-me.t.me%2F@evil.com/"})
		CHECK(!OpensWithoutConfirming(url));
	CHECK(OpensWithoutConfirming("https://t.me/a\\b"));   // after the first "/": the path

	// Reports: done, a question with options, or ads hidden.
	CHECK(ParseSponsoredReport({{"@type", "reportSponsoredResultOk"}}).kind
		== SponsoredReport::kReported);
	CHECK(ParseSponsoredReport({{"@type", "reportSponsoredResultAdsHidden"}}).kind
		== SponsoredReport::kAdsHidden);
	CHECK(ParseSponsoredReport({{"@type", "reportSponsoredResultPremiumRequired"}}).kind
		== SponsoredReport::kPremiumRequired);
	CHECK(ParseSponsoredReport({{"@type", "error"}, {"code", 400}}).kind
		== SponsoredReport::kFailed);
	SponsoredReport question = ParseSponsoredReport({{"@type",
		"reportSponsoredResultOptionRequired"}, {"title", "What's wrong with this ad?"},
		{"options", {{{"@type", "reportOption"}, {"id", "AQI="}, {"text", "I don't like it"}},
			{{"@type", "reportOption"}, {"id", "AwQ="}, {"text", "Misleading"}}}}});
	CHECK(question.kind == SponsoredReport::kChooseOption);
	CHECK(question.title == "What's wrong with this ad?" && question.options.size() == 2);
	CHECK(question.options[1].id == "AwQ=" && question.options[1].text == "Misleading");
	CHECK(ParseSponsoredReport({{"@type", "reportSponsoredResultOptionRequired"},
		{"title", "?"}, {"options", json::array()}}).kind == SponsoredReport::kFailed);

	json get = request::Sponsored(-1003);
	CHECK(get["@type"] == "getChatSponsoredMessages" && get["chat_id"] == -1003);
	CHECK(get["@extra"] == "sponsored:-1003");
	json click = request::ClickSponsored(-1003, -1048576, true);
	CHECK(click["@type"] == "clickChatSponsoredMessage" && click["message_id"] == -1048576);
	CHECK(click["is_media_click"] == true && click["from_fullscreen"] == false);
	json report = request::ReportSponsored(-1003, -1048576, "AwQ=");
	CHECK(report["@type"] == "reportChatSponsoredMessage" && report["option_id"] == "AwQ=");
	CHECK(report["@extra"] == "sponsored_report:-1003:-1048576");
}


static void
TestVoiceRecording()
{
	// Packing is the inverse of Telegram's unpacking.
	std::string levels;
	for (int i = 0; i < 100; i++)
		levels += (char)(i * 7 % 32);
	std::string packed = PackWaveform(levels);
	CHECK(packed.size() == 63);
	CHECK(UnpackWaveform(packed).substr(0, 100) == levels);
	CHECK(EncodeBase64("Man") == "TWFu" && EncodeBase64("Ma") == "TWE=" && EncodeBase64("M") == "TQ==");
	CHECK(DecodeBase64(EncodeBase64(packed)) == packed);

	// 44.1 kHz stereo to 48 kHz mono, in uneven chunks: the right length,
	// and a sine stays a sine.
	Resampler resampler(44100, 2);
	std::vector<float> in, out;
	for (int i = 0; i < 44100; i++) {
		float v = (float)std::sin(2 * M_PI * 440 * i / 44100.0);
		in.push_back(v);
		in.push_back(v);
	}
	size_t done = 0;
	for (size_t chunk : {1000, 1, 7000, 513, 35586}) {
		resampler.Process(in.data() + done * 2, chunk, out);
		done += chunk;
	}
	CHECK(done == 44100);
	CHECK(out.size() > 47990 && out.size() <= 48000);
	double worst = 0;
	for (size_t i = 0; i < out.size(); i++)
		worst = std::max(worst, std::fabs(out[i] - std::sin(2 * M_PI * 440 * i / 48000.0)));
	CHECK(worst < 0.01);

	// The waveform: quiet then loud gives low bars then full ones; the
	// level is the peak since it was last taken.
	WaveformMeter meter;
	std::vector<float> quiet(48000, 0.05f), loud(48000, -0.5f);
	meter.Add(quiet.data(), quiet.size());
	CHECK(std::fabs(meter.TakeLevel() - 0.05f) < 1e-6 && meter.TakeLevel() == 0);
	meter.Add(loud.data(), loud.size());
	std::string bars = meter.Levels();
	CHECK(bars.size() == 100 && bars[0] == 3 && bars[99] == 31);
	CHECK(std::fabs(meter.Seconds() - 2.0) < 1e-9);
	CHECK(WaveformMeter().Levels().empty());

	json send = request::SendVoice(42, "/tmp/v.ogg", 2, bars, 7);
	const json& note = send["input_message_content"]["voice_note"];
	CHECK(send["input_message_content"]["@type"] == "inputMessageVoiceNote");
	CHECK(note["voice_note"]["path"] == "/tmp/v.ogg" && note["duration"] == 2);
	CHECK(UnpackWaveform(DecodeBase64(note["waveform"].get<std::string>())).substr(0, 100) == bars);
	CHECK(send["reply_to"]["message_id"] == 7);
	CHECK(request::RecordingVoice(42, true)["action"]["@type"] == "chatActionRecordingVoiceNote");
}


static void
TestMentions()
{
	std::string q;
	size_t at = 0;
	CHECK(MentionQuery("hi @mi", 6, &q, &at) && q == "mi" && at == 3);
	CHECK(MentionQuery("@", 1, &q, &at) && q.empty() && at == 0);
	CHECK(MentionQuery("ask @J\xC3\xB6", 8, &q, &at) && q == "J\xC3\xB6");  // Jö
	CHECK(MentionQuery("hi @mira and", 8, &q, &at) && q == "mira");  // cursor mid-text
	CHECK(!MentionQuery("hi @mira and", 12, &q, &at));   // past the word
	CHECK(!MentionQuery("mail me@home", 12, &q, &at));   // an address
	CHECK(!MentionQuery("plain", 5, &q, &at));
	CHECK(!MentionQuery("a@", 2, &q, &at));

	size_t cursor = 0;
	CHECK(InsertMention("hi @mi", 3, 6, "Mira Okafor", "mira_o", &cursor) == "hi @mira_o "
		&& cursor == 11);
	CHECK(InsertMention("hi @an, ok", 3, 6, "Ann", "", &cursor) == "hi Ann , ok" && cursor == 7);
	CHECK(InsertMention("@j later", 0, 2, "Jonas", "", &cursor) == "Jonas later" && cursor == 6);
	CHECK(FirstName("Ann Smith") == "Ann" && FirstName("Bo") == "Bo");

	// Offsets count UTF-16 units: the emoji before "Ann" is two.
	std::string text = "\xF0\x9F\x98\x80 Ann and Bo";
	CHECK(Utf8ToUtf16(text, 4) == 2 && Utf8ToUtf16(text, text.size()) == 13);
	json entities = MentionEntities(text, {{"Ann", 5}, {"Cy", 6}, {"Bo", 7}});
	CHECK(entities.size() == 2);
	CHECK(entities[0]["offset"] == 3 && entities[0]["length"] == 3
		&& entities[0]["type"]["user_id"] == 5);
	CHECK(entities[1]["offset"] == 11 && entities[1]["type"]["@type"] == "textEntityTypeMentionName");
	// A whole word, nearest where it was put, even after edits before it.
	CHECK(MentionEntities("Annual report for Ann", {{"Ann", 5}})[0]["offset"] == 18);
	entities = MentionEntities("Hey Alex and Alex", {{"Alex", 1}, {"Alex", 2}}, {0, 9});
	CHECK(entities[0]["offset"] == 4 && entities[1]["offset"] == 13);
	// Where it was put wins, even beside non-ASCII text; a stale offset past
	// the end falls back to searching.
	CHECK(MentionEntities("Ann\xE2\x80\x99s file", {{"Ann", 5}}, {0})[0]["offset"] == 0);
	CHECK(MentionEntities("for Ann", {{"Ann", 5}}, {50})[0]["offset"] == 4);
	json send = request::SendText(42, text, 0, entities);
	CHECK(send["input_message_content"]["text"]["entities"].size() == 2);
	CHECK(!request::SendText(42, "plain")["input_message_content"]["text"].contains("entities"));

	json members = {{"@type", "chatMembers"}, {"total_count", 3}, {"members", json::array({
		{{"member_id", {{"@type", "messageSenderUser"}, {"user_id", 5}}}},
		{{"member_id", {{"@type", "messageSenderChat"}, {"chat_id", -9}}}},
		{{"member_id", {{"@type", "messageSenderUser"}, {"user_id", 7}}}}})}};
	CHECK(MemberUserIds(members) == std::vector<int64_t>({5, 7}));
	CHECK(request::SearchMembers(-1, "mi", "m:1")["query"] == "mi");
	CHECK(request::UnreadMentions(-1, "x")["filter"]["@type"] == "searchMessagesFilterUnreadMention");

	// Usernames come with users.
	Names names;
	names.Apply({{"@type", "updateUser"}, {"user", {{"id", 5}, {"first_name", "Mira"},
		{"usernames", {{"active_usernames", {"mira_o", "mira2"}}}}}}});
	names.Apply({{"@type", "updateUser"}, {"user", {{"id", 6}, {"first_name", "Cy"}}}});
	CHECK(names.Username(5) == "mira_o" && names.Username(6).empty() && names.Username(8).empty());
}


static void
TestSendingFiles()
{
	CHECK(IsPlayableVideo("video/mp4", "/a/b") && IsPlayableVideo("", "/a/Clip.MOV"));
	CHECK(!IsPlayableVideo("video/webm", "/a/clip.webm") && !IsPlayableVideo("", "/a/notes.txt"));

	CHECK(ViewsInApp(Media::kPhoto) && ViewsInApp(Media::kVideo) && ViewsInApp(Media::kAnimation)
		&& ViewsInApp(Media::kVideoNote));
	CHECK(!ViewsInApp(Media::kDocument) && !ViewsInApp(Media::kVoice) && !ViewsInApp(Media::kSticker)
		&& !ViewsInApp(Media::kIcon));
	CHECK(LoopsInViewer(Media::kAnimation) && !LoopsInViewer(Media::kVideo));
	CHECK(PlayerTime(0) == "0:00" && PlayerTime(7.9) == "0:07" && PlayerTime(725) == "12:05");
	CHECK(PlayerTime(3723) == "1:02:03" && PlayerTime(-3) == "0:00");

	auto file = [](OutgoingFile::Kind kind, const char* path) {
		OutgoingFile f;
		f.kind = kind;
		f.path = path;
		f.width = 640;
		f.height = 480;
		f.duration = kind == OutgoingFile::kVideo ? 12 : 0;
		return f;
	};
	// One photo: a plain message with the caption and the reply.
	std::vector<json> r = request::SendFiles(42, {file(OutgoingFile::kPhoto, "/p1.jpg")}, "Hi", 7);
	CHECK(r.size() == 1 && r[0]["@type"] == "sendMessage");
	CHECK(r[0]["input_message_content"]["caption"]["text"] == "Hi" && r[0]["reply_to"]["message_id"] == 7);

	// Photo, video, photo, a document, then a photo: an album of three (caption
	// on its first), the document alone, the last photo alone; one reply.
	r = request::SendFiles(42, {file(OutgoingFile::kPhoto, "/p1.jpg"),
		file(OutgoingFile::kVideo, "/v.mp4"), file(OutgoingFile::kPhoto, "/p2.jpg"),
		file(OutgoingFile::kDocument, "/d.pdf"), file(OutgoingFile::kPhoto, "/p3.jpg")}, "Trip", 7);
	CHECK(r.size() == 3);
	CHECK(r[0]["@type"] == "sendMessageAlbum" && r[0]["input_message_contents"].size() == 3);
	const json& album = r[0]["input_message_contents"];
	CHECK(album[0]["caption"]["text"] == "Trip" && album[1]["caption"]["text"] == "");
	CHECK(album[1]["@type"] == "inputMessageVideo" && album[1]["video"]["duration"] == 12
		&& album[1]["video"]["supports_streaming"] == true && album[1]["video"]["width"] == 640);
	CHECK(r[0]["reply_to"]["message_id"] == 7 && !r[1].contains("reply_to") && !r[2].contains("reply_to"));
	CHECK(r[1]["input_message_content"]["@type"] == "inputMessageDocument");
	CHECK(r[1]["input_message_content"]["caption"]["text"] == "");
	CHECK(r[2]["@type"] == "sendMessage");

	// Twelve photos: ten, then two.
	std::vector<OutgoingFile> many(12, file(OutgoingFile::kPhoto, "/p.jpg"));
	r = request::SendFiles(42, many, "", 0);
	CHECK(r.size() == 2 && r[0]["input_message_contents"].size() == 10
		&& r[1]["input_message_contents"].size() == 2);
	// Two documents: one by one.
	r = request::SendFiles(42, {file(OutgoingFile::kDocument, "/a"), file(OutgoingFile::kDocument, "/b")}, "x");
	CHECK(r.size() == 2 && r[0]["@type"] == "sendMessage" && r[1]["@type"] == "sendMessage");
	// A GIF between photos: an animation of its own, which splits the album.
	r = request::SendFiles(42, {file(OutgoingFile::kPhoto, "/p1.jpg"),
		file(OutgoingFile::kAnimation, "/cat.gif"), file(OutgoingFile::kPhoto, "/p2.jpg")}, "Look", 0);
	CHECK(r.size() == 3 && r[1]["@type"] == "sendMessage"
		&& r[1]["input_message_content"]["@type"] == "inputMessageAnimation"
		&& r[1]["input_message_content"]["animation"]["animation"]["path"] == "/cat.gif"
		&& r[1]["input_message_content"]["animation"]["width"] == 640
		&& r[0]["input_message_content"]["caption"]["text"] == "Look");
	CHECK(IsGif("image/gif", "/x") && IsGif("", "/a/Cat.GIF") && !IsGif("image/png", "/a.png")
		&& !IsGif("", "/gif"));
	// Replacing a sent photo edits that message rather than sending one.
	json edit = request::EditMedia(42, 9, file(OutgoingFile::kPhoto, "/new.jpg"), "Better");
	CHECK(edit["@type"] == "editMessageMedia" && edit["message_id"] == 9
		&& edit["input_message_content"]["@type"] == "inputMessagePhoto"
		&& edit["input_message_content"]["photo"]["photo"]["path"] == "/new.jpg"
		&& edit["input_message_content"]["caption"]["text"] == "Better");
	edit = request::EditCaption(42, 9, "");
	CHECK(edit["@type"] == "editMessageCaption" && edit["caption"]["text"] == "");
}


static void
TestUnreadChats()
{
	ChatList list;
	CHECK(list.UnreadChats() == 0);
	list.Apply(NewChat(1, "Ann", "100"));
	list.Apply(NewChat(2, "Bo", "90"));
	list.Apply(NewChat(3, "Cy", "80"));
	list.Apply({{"@type", "updateChatReadInbox"}, {"chat_id", 1}, {"last_read_inbox_message_id", 0},
		{"unread_count", 4}});
	CHECK(list.UnreadChats() == 1);
	list.Apply({{"@type", "updateChatIsMarkedAsUnread"}, {"chat_id", 2}, {"is_marked_as_unread", true}});
	CHECK(list.UnreadChats() == 2);
	// Muted: not counted, unless someone mentions you.
	list.Apply({{"@type", "updateChatNotificationSettings"}, {"chat_id", 1},
		{"notification_settings", {{"use_default_mute_for", false}, {"mute_for", 1000000}}}});
	CHECK(list.UnreadChats() == 1);
	list.Apply({{"@type", "updateChatUnreadMentionCount"}, {"chat_id", 1}, {"unread_mention_count", 1}});
	CHECK(list.UnreadChats() == 2);
}


static void
TestProfile()
{
	Profile me;
	json user = {{"@type", "user"}, {"id", 77}, {"first_name", "Ian"}, {"last_name", "D"},
		{"usernames", {{"active_usernames", {"ian_d"}}}},
		{"profile_photo", {{"id", "5551234567890"}, {"small", File(40)}, {"big", File(41)},
			{"minithumbnail", {{"data", "AAEC"}}}}}};
	CHECK(me.Apply(user));
	CHECK(me.userId == 77 && me.firstName == "Ian" && me.lastName == "D" && me.username == "ian_d");
	CHECK(me.photoId == 5551234567890LL && me.photoFileId == 41 && me.photoPreview.size() == 3);
	// Someone else's update isn't ours; ours is.
	json other = {{"@type", "updateUser"}, {"user", {{"id", 78}, {"first_name", "Bo"}}}};
	CHECK(!me.Apply(other) && me.firstName == "Ian");
	json renamed = {{"@type", "updateUser"}, {"user", {{"id", 77}, {"first_name", "Ian"},
		{"last_name", ""}}}};
	CHECK(me.Apply(renamed) && me.lastName.empty() && me.photoId == 0 && me.username.empty());
	CHECK(me.Apply({{"@type", "userFullInfo"}, {"bio", {{"text", "Haiku fan"}}}}) && me.bio == "Haiku fan");
	CHECK(me.Apply({{"@type", "updateUserFullInfo"}, {"user_id", 77},
		{"user_full_info", {{"bio", {{"text", "New"}}}}}}) && me.bio == "New");
	CHECK(!me.Apply({{"@type", "updateUserFullInfo"}, {"user_id", 78},
		{"user_full_info", {{"bio", {{"text", "Not mine"}}}}}}) && me.bio == "New");

	CHECK(ProfileProblem("", "x", "") == "Enter a first name.");
	CHECK(ProfileProblem("  ", "", "") == "Enter a first name.");
	CHECK(ProfileProblem("Ian", "", "").empty());
	CHECK(!ProfileProblem(std::string(65, 'a'), "", "").empty());
	std::string bio;
	for (int i = 0; i < 70; i++)
		bio += "\xC3\xA9";   // é: 70 characters, 140 bytes
	CHECK(CharacterCount(bio) == 70 && ProfileProblem("Ian", "", bio).empty());
	// Telegram counts UTF-16 units: an emoji outside the BMP is two.
	CHECK(CharacterCount("\xF0\x9F\x98\x80") == 2 && CharacterCount("\xC3\xA9") == 1);
	CHECK(!ProfileProblem("Ian", "", bio + "x").empty());

	json reply = {{"@type", "sessions"}, {"sessions", json::array({
		{{"id", "11"}, {"is_current", false}, {"application_name", "Telegram Android"},
			{"application_version", "11.2"}, {"device_model", "Pixel 8"}, {"platform", "Android"},
			{"system_version", "14"}, {"location", "Berlin, Germany"}, {"last_active_date", 900}},
		{{"id", "12"}, {"is_current", true}, {"application_name", "Powergram"},
			{"application_version", "0.2.3"}, {"device_model", "Haiku"}, {"platform", "Haiku"},
			{"system_version", "R1/beta6"}, {"last_active_date", 1000}},
		{{"id", "13"}, {"is_current", false}, {"application_name", "Telegram Desktop"},
			{"device_model", "MacBook Pro"}, {"platform", "macOS"}, {"system_version", "14.4"},
			{"last_active_date", 950}, {"is_unconfirmed", true}}})}};
	std::vector<Session> sessions = ParseSessions(reply);
	CHECK(sessions.size() == 3 && sessions[0].current && sessions[0].id == 12);
	CHECK(sessions[0].application == "Powergram 0.2.3" && sessions[0].device == "Haiku, Haiku R1/beta6");
	CHECK(sessions[1].id == 13 && sessions[1].unconfirmed && sessions[1].application == "Telegram Desktop");
	CHECK(sessions[1].device == "MacBook Pro, macOS 14.4");
	CHECK(sessions[2].device == "Pixel 8, Android 14" && sessions[2].location == "Berlin, Germany");

	CHECK(ActiveText(1000, 1100) == "online");
	CHECK(ActiveText(1000, 1000 + 12 * 60) == "12 minutes ago");
	CHECK(ActiveText(1000, 1000 + 3600) == "an hour ago");
	CHECK(ActiveText(1000, 1000 + 5 * 3600) == "5 hours ago");
	CHECK(ActiveText(1000, 1000 + 30 * 3600) == "yesterday");
	CHECK(ActiveText(1000, 1000 + 5 * 86400).empty());

	CHECK(request::SetName("Ian", "", "p")["@type"] == "setName");
	CHECK(request::SetProfilePhoto("/a.jpg", "p")["photo"]["photo"]["path"] == "/a.jpg");
	CHECK(request::DeleteProfilePhoto(5551234567890LL, "p")["profile_photo_id"] == "5551234567890");
	CHECK(request::TerminateSession(13, "p")["session_id"] == "13");
	CHECK(request::TerminateOtherSessions("p")["@type"] == "terminateAllOtherSessions");
}


static void
TestAvailableReactions()
{
	auto emoji = [](const char* e, bool premium = false) {
		return json{{"type", {{"@type", "reactionTypeEmoji"}, {"emoji", e}}}, {"needs_premium", premium}};
	};
	json available = {{"@type", "availableReactions"},
		{"top_reactions", json::array({emoji("\xF0\x9F\x91\x8D"), emoji("\xE2\x9D\xA4"),
			{{"type", {{"@type", "reactionTypeCustomEmoji"}, {"custom_emoji_id", "5"}}}}})},
		{"recent_reactions", json::array({emoji("\xE2\x9D\xA4"), emoji("\xF0\x9F\x94\xA5", true)})},
		{"popular_reactions", json::array({emoji("\xF0\x9F\x98\x82")})}};
	std::vector<std::string> list = ParseAvailableReactions(available);
	// Telegram's heart is the bare U+2764, as it gives it.
	CHECK(list == std::vector<std::string>({"\xF0\x9F\x91\x8D", "\xE2\x9D\xA4", "\xF0\x9F\x98\x82"}));
	CHECK(ParseAvailableReactions(available, 2).size() == 2);
	CHECK(ParseAvailableReactions({{"@type", "availableReactions"}, {"top_reactions", json::array()}}).empty());
	CHECK(request::AvailableReactions(1, 2, "x")["@type"] == "getMessageAvailableReactions");
}


static void
TestHaikuIcons()
{
	// An HVIF file is drawn; other documents get a card.
	json message = Msg(42, 1, "");
	message["content"] = {{"@type", "messageDocument"}, {"document", {{"file_name", "Plane.HVIF"},
		{"mime_type", "application/octet-stream"}, {"document", File(55)}}}, {"caption", {{"text", ""}}}};
	Message parsed = ParseMessage(message);
	CHECK(parsed.media.kind == Media::kIcon && parsed.media.fileId == 55 && parsed.media.fullFileId == 55);
	CHECK(parsed.text.empty() && parsed.media.fileName == "Plane.HVIF");
	CHECK(IsHaikuIcon({{"file_name", "icon"}, {"mime_type", "image/x-hvif"}}));
	CHECK(!IsHaikuIcon({{"file_name", "notes.pdf"}, {"mime_type", "application/pdf"}}));
}


// Logging in with a QR code: the request, the link TDLib gives, and the
// code drawn from it.
static void
TestQrLogin()
{
	AuthFlow auth(TdParams{});
	json request = auth.QrRequest();
	CHECK(Str(request, "@type") == "requestQrCodeAuthentication");
	CHECK(request["other_user_ids"].is_array() && request["other_user_ids"].empty());
	CHECK(AuthFlow::IsAuthReply(request));

	const std::string link = "tg://login?token=AQKx2PmVZ3c4uVq1_mNbYpTj0mUeQxV9gsQjEz5oW8kRqA";
	std::vector<json> out;
	CHECK(auth.Handle({{"@type", "updateAuthorizationState"}, {"authorization_state",
		{{"@type", "authorizationStateWaitOtherDeviceConfirmation"}, {"link", link}}}}, out));
	CHECK(auth.State().step == AuthStep::OtherDevice && auth.State().link == link);
	CHECK(out.empty());

	QrMatrix qr = EncodeQr(link);
	// Version 4 or 5 (33 or 37 modules) for a link this long.
	CHECK(qr.size >= 29 && qr.size <= 41 && (qr.size - 21) % 4 == 0);
	CHECK((int)qr.modules.size() == qr.size * qr.size);
	// The three finder patterns: a dark ring, a light ring, a dark centre.
	auto finder = [&](int left, int top) {
		bool ok = true;
		for (int y = 0; y < 7; y++) {
			for (int x = 0; x < 7; x++) {
				bool ring = x == 0 || y == 0 || x == 6 || y == 6;
				bool centre = x >= 2 && x <= 4 && y >= 2 && y <= 4;
				ok &= qr.Dark(left + x, top + y) == (ring || centre);
			}
		}
		return ok;
	};
	CHECK(finder(0, 0) && finder(qr.size - 7, 0) && finder(0, qr.size - 7));
	CHECK(!finder(qr.size - 7, qr.size - 7));
	CHECK(!qr.Dark(-1, 0) && !qr.Dark(0, qr.size));
	// The same link gives the same code; another gives another.
	CHECK(EncodeQr(link).modules == qr.modules);
	CHECK(EncodeQr(link + "x").modules != qr.modules);
	// Too long for any QR code: none.
	CHECK(EncodeQr(std::string(8000, 'a')).size == 0);
}


// Secret chats: the chat list knows them, their state is followed, the
// key picture comes from the key hash, and the timer and requests.
static void
TestSecretChats()
{
	CHECK(Bool(AuthFlow(TdParams{}).ParametersRequest(), "use_secret_chats"));

	ChatList list;
	list.Apply({{"@type", "updateNewChat"}, {"chat", {{"id", -5000000777LL}, {"title", "Mira Okafor"},
		{"type", {{"@type", "chatTypeSecret"}, {"secret_chat_id", 77}, {"user_id", 501}}},
		{"message_auto_delete_time", 0},
		{"positions", json::array({{{"list", {{"@type", "chatListMain"}}}, {"order", "9"}}})}}}});
	list.Apply({{"@type", "updateNewChat"}, {"chat", {{"id", 501}, {"title", "Mira Okafor"},
		{"type", {{"@type", "chatTypePrivate"}, {"user_id", 501}}}}}});
	const Chat* secret = list.Find(-5000000777LL);
	CHECK(secret != nullptr && secret->secret && secret->secretChatId == 77 && secret->userId == 501);
	CHECK(secret->kind == Chat::kPrivate);
	CHECK(!list.Find(501)->secret && list.Find(501)->userId == 501);
	list.Apply({{"@type", "updateChatMessageAutoDeleteTime"}, {"chat_id", -5000000777LL},
		{"message_auto_delete_time", 30}});
	CHECK(list.Find(-5000000777LL)->autoDelete == 30);
	// Deleting it ends it first.
	std::vector<json> del = ChatList::DeleteRequests(*list.Find(-5000000777LL));
	CHECK(del.size() == 2 && Str(del[0], "@type") == "closeSecretChat"
		&& Int(del[0], "secret_chat_id") == 77 && Str(del[1], "@type") == "deleteChatHistory");
	CHECK(ChatList::DeleteRequests(*list.Find(501)).size() == 1);

	SecretChats chats;
	auto update = [](const char* state, bool outbound, const std::string& hash) {
		return json{{"@type", "updateSecretChat"}, {"secret_chat", {{"@type", "secretChat"},
			{"id", 77}, {"user_id", 501}, {"state", {{"@type", state}}},
			{"is_outbound", outbound}, {"key_hash", hash}}}};
	};
	CHECK(chats.Apply(update("secretChatStatePending", true, "")));
	CHECK(!chats.Apply({{"@type", "updateUser"}}));
	const SecretChat* s = chats.Find(77);
	CHECK(s != nullptr && s->state == SecretChat::kPending && s->outbound && s->userId == 501);
	CHECK(SecretChatNotice(*s, "Mira") == "Waiting for Mira to come online\xE2\x80\xA6");
	chats.Apply(update("secretChatStatePending", false, ""));
	CHECK(SecretChatNotice(*chats.Find(77), "Mira") == "Starting the secret chat\xE2\x80\xA6");

	// Ready, with a 36-byte key hash (base64 in TDLib's JSON).
	std::string hash;
	for (int i = 0; i < 36; i++)
		hash += (char)(i * 37 + 11);
	chats.Apply(update("secretChatStateReady", true, EncodeBase64(hash)));
	s = chats.Find(77);
	CHECK(s->state == SecretChat::kReady && s->keyHash == hash);
	CHECK(SecretChatNotice(*s, "Mira").empty());
	std::vector<uint8_t> picture = KeyPicture(s->keyHash);
	CHECK(picture.size() == 144);
	// Two bits a square, low bits of each byte first: byte 0 is 11 (0b00001011).
	CHECK(picture[0] == 3 && picture[1] == 2 && picture[2] == 0 && picture[3] == 0);
	// Byte 35 (35 * 37 + 11 = 1306, so 0x1A) gives the last four squares.
	CHECK(picture[140] == 2 && picture[141] == 2 && picture[142] == 1 && picture[143] == 0);
	CHECK(KeyPicture("short").empty());
	CHECK(kKeyPictureColors[0] == 0xffffff);

	chats.Apply(update("secretChatStateClosed", true, ""));
	CHECK(SecretChatNotice(*chats.Find(77), "") == "This secret chat has ended.");
	CHECK(chats.Find(78) == nullptr);

	// The timer.
	const std::vector<int32_t>& times = SelfDestructTimes();
	CHECK(times.front() == 0 && times.back() == 604800);
	CHECK(SelfDestructText(0) == "Off" && SelfDestructText(1) == "1 second");
	CHECK(SelfDestructText(15) == "15 seconds" && SelfDestructText(60) == "1 minute");
	CHECK(SelfDestructText(3600) == "1 hour" && SelfDestructText(86400) == "1 day");
	CHECK(SelfDestructText(604800) == "1 week" && SelfDestructText(90) == "90 seconds");
	json timer = request::SetSelfDestruct(-5000000777LL, 30);
	CHECK(Str(timer, "@type") == "setChatMessageAutoDeleteTime"
		&& Int(timer, "message_auto_delete_time") == 30);
	json start = request::NewSecretChat(501, "secret");
	CHECK(Str(start, "@type") == "createNewSecretChat" && Int(start, "user_id") == 501
		&& Str(start, "@extra") == "secret");
}


// Contacts: followed through updateUser, the getContacts reply settling
// who is one, matching names in any case and phone numbers, and the
// requests that start chats.
static void
TestContacts()
{
	auto user = [](int64_t id, const char* first, const char* last, const char* username,
		const char* phone, bool contact) {
		json u = {{"@type", "user"}, {"id", id}, {"first_name", first}, {"last_name", last},
			{"phone_number", phone}, {"is_contact", contact}, {"type", {{"@type", "userTypeRegular"}}}};
		if (*username)
			u["usernames"] = {{"active_usernames", {username}}};
		return json{{"@type", "updateUser"}, {"user", u}};
	};
	Contacts contacts;
	CHECK(!contacts.Loaded());
	CHECK(contacts.Apply(user(1, "Ann", "Smith", "annsmith", "15550100001", true)));
	CHECK(contacts.Apply(user(2, "\xD0\x91\xD0\xBE\xD0\xB3\xD0\xB4\xD0\xB0\xD0\xBD", "", "", "380501234567", true)));
	CHECK(!contacts.Apply(user(3, "Stranger", "", "stranger", "", false)));
	CHECK(contacts.Apply(user(4, "Zed", "Alpha", "", "4915100000", true)));
	CHECK(!contacts.Apply(json{{"@type", "updateChatTitle"}}));
	// Sorted by name; the stranger isn't a contact.
	std::vector<Contact> all = contacts.Matching("");
	CHECK(all.size() == 3 && all[0].id == 1 && all[1].id == 4 && all[2].id == 2);
	CHECK(all[0].Name() == "Ann Smith" && all[0].username == "annsmith");
	// Words of the name, any case, Cyrillic too; usernames; phone digits.
	CHECK(contacts.Matching("smi").size() == 1 && contacts.Matching("SMITH")[0].id == 1);
	CHECK(contacts.Matching("ann sm").size() == 1);
	CHECK(contacts.Matching("mith").empty());
	CHECK(contacts.Matching("\xD0\xB1\xD0\xBE\xD0\xB3").size() == 1);   // "бог" finds "Богдан"
	CHECK(contacts.Matching("@ann").size() == 1 && contacts.Matching("@").empty());
	CHECK(contacts.Matching("annsm")[0].id == 1);
	CHECK(contacts.Matching("+380 50").size() == 1 && contacts.Matching("555").size() == 1);
	CHECK(contacts.Matching("12").empty());
	// The reply to getContacts decides: Zed isn't one any more, the stranger is.
	contacts.SetContacts(json{{"@type", "users"}, {"total_count", 3}, {"user_ids", {1, 2, 3}}});
	CHECK(contacts.Loaded());
	all = contacts.Matching("");
	CHECK(all.size() == 3 && all[0].id == 1 && all[1].id == 3 && all[2].id == 2);
	CHECK(contacts.Find(4) != nullptr && !contacts.Find(4)->contact);
	CHECK(contacts.Find(99) == nullptr);
	// A contact removed elsewhere is a change.
	CHECK(contacts.Apply(user(1, "Ann", "Smith", "annsmith", "15550100001", false)));
	CHECK(contacts.Matching("ann").empty());
	json deleted = user(5, "", "", "", "", true);
	deleted["user"]["type"] = {{"@type", "userTypeDeleted"}};
	contacts.Apply(deleted);
	CHECK(contacts.Find(5)->Name() == "Deleted account" && contacts.Matching("").size() == 2);

	CHECK(UserIds(json{{"user_ids", {"7", 8}}}) == std::vector<int64_t>({7, 8}));
	CHECK(ChatIds(json{{"@type", "chats"}, {"chat_ids", {-100123}}}) == std::vector<int64_t>({-100123}));
	CHECK(ChatIds(json{{"@type", "error"}}).empty());

	json created = {{"@type", "createdBasicGroupChat"}, {"chat_id", -4001},
		{"failed_to_add_members", {{"@type", "failedToAddMembers"}, {"failed_to_add_members",
			{{{"@type", "failedToAddMember"}, {"user_id", 2}}}}}}};
	CHECK(CreatedChatId(created) == -4001 && FailedMembers(created) == std::vector<int64_t>({2}));
	CHECK(CreatedChatId(json{{"@type", "chat"}, {"id", -1007}}) == -1007);
	CHECK(CreatedChatId(json{{"@type", "error"}}) == 0);
	CHECK(FailedMembers(json{{"@type", "failedToAddMembers"}, {"failed_to_add_members", json::array()}}).empty());

	CHECK(ChatTitleProblem("  ") == "Enter a name.");
	CHECK(ChatTitleProblem(std::string(128, 'x')).empty());
	CHECK(!ChatTitleProblem(std::string(129, 'x')).empty());
	CHECK(ChatDescriptionProblem(std::string(255, 'x')).empty());
	CHECK(!ChatDescriptionProblem(std::string(256, 'x')).empty());

	CHECK(Str(request::GetContacts("c"), "@type") == "getContacts");
	json search = request::SearchPublicChats(" @telegram ", "s");
	CHECK(Str(search, "@type") == "searchPublicChats" && Str(search, "query") == "telegram");
	json add = request::ImportContact("1 555 010 2030", " Mira ", "", "add");
	CHECK(Str(add, "@type") == "importContacts"
		&& Str(add["contacts"][0], "phone_number") == "+15550102030"
		&& Str(add["contacts"][0], "first_name") == "Mira");
	CHECK(Str(request::RemoveContact(3, "r"), "@type") == "removeContacts");
	json group = request::NewGroup(" Book club ", {1, 2}, "g");
	CHECK(Str(group, "@type") == "createNewBasicGroupChat" && Str(group, "title") == "Book club"
		&& group["user_ids"] == json({1, 2}));
	CHECK(request::NewGroup("Solo", {}, "g")["user_ids"].is_array());
	json channel = request::NewChannel("News", "Daily", "ch");
	CHECK(Str(channel, "@type") == "createNewSupergroupChat" && Bool(channel, "is_channel")
		&& Str(channel, "description") == "Daily");
	json members = request::AddMembers(-1007, {1}, "m");
	CHECK(Str(members, "@type") == "addChatMembers" && Int(members, "chat_id") == -1007);
}


// Sending without sound, scheduled or when online; scheduled messages kept
// out of the history and listed apart; polls and quizzes; places from
// coordinates and map links.
static void
TestCompose()
{
	SendOptions none;
	json plain = request::SendTextWith(5, "hi", 0, json(), none);
	CHECK(Str(plain, "@type") == "sendMessage" && !plain.contains("options"));
	SendOptions silent;
	silent.silent = true;
	json quiet = request::SendTextWith(5, "hi", 9, json(), silent);
	CHECK(Bool(quiet["options"], "disable_notification") && !quiet["options"].contains("scheduling_state")
		&& Int(quiet["reply_to"], "message_id") == 9);
	SendOptions later;
	later.sendAt = 1800000000;
	json at = request::SendTextWith(5, "hi", 0, json(), later);
	CHECK(Str(at["options"]["scheduling_state"], "@type") == "messageSchedulingStateSendAtDate"
		&& Int(at["options"]["scheduling_state"], "send_date") == 1800000000
		&& !Bool(at["options"], "disable_notification", true));
	SendOptions online;
	online.whenOnline = true;
	CHECK(Str(request::SendTextWith(5, "hi", 0, json(), online)["options"]["scheduling_state"],
		"@type") == "messageSchedulingStateSendWhenOnline");

	CHECK(ParseClock("21:30") == 21 * 60 + 30 && ParseClock(" 9:05 ") == 9 * 60 + 5);
	CHECK(ParseClock("9.05") == 545 && ParseClock("9") == 540 && ParseClock("0:00") == 0);
	CHECK(ParseClock("9 pm") == 21 * 60 && ParseClock("9:30PM") == 21 * 60 + 30);
	CHECK(ParseClock("8:41\xE2\x80\xAF" "AM") == 8 * 60 + 41 && ParseClock("8:41\xC2\xA0pm") == 20 * 60 + 41);
	CHECK(ParseClock("12am") == 0 && ParseClock("12 pm") == 720 && ParseClock("11:59 p.m.") == 1439);
	CHECK(ParseClock("24:00") == -1 && ParseClock("9:7") == -1 && ParseClock("13 pm") == -1);
	CHECK(ParseClock("") == -1 && ParseClock("noon") == -1 && ParseClock("9:30 tomorrow") == -1);
	CHECK(ScheduleProblem(1000, 1000) == "Choose a time in the future.");
	CHECK(ScheduleProblem(1000 + 3600, 1000).empty());
	CHECK(!ScheduleProblem(1000 + 366 * 86400, 1000).empty());

	// The history leaves scheduled messages out; the scheduled list has them.
	auto message = [](int64_t id, const char* text, int64_t sendAt) {
		json m = {{"@type", "message"}, {"id", id}, {"chat_id", 5}, {"is_outgoing", true},
			{"date", 0}, {"content", {{"@type", "messageText"},
				{"text", {{"@type", "formattedText"}, {"text", text}}}}}};
		if (sendAt > 0)
			m["scheduling_state"] = {{"@type", "messageSchedulingStateSendAtDate"}, {"send_date", sendAt}};
		else if (sendAt < 0)
			m["scheduling_state"] = {{"@type", "messageSchedulingStateSendWhenOnline"}};
		return m;
	};
	CHECK(IsScheduled(message(1, "a", 100)) && !IsScheduled(message(1, "a", 0)));
	ChatHistory history(5);
	CHECK(!history.Apply({{"@type", "updateNewMessage"}, {"message", message(70, "later", 2000)}}));
	CHECK(history.Apply({{"@type", "updateNewMessage"}, {"message", message(71, "now", 0)}}));
	CHECK(history.Sorted().size() == 1);

	ScheduledMessages scheduled(5);
	scheduled.Set({{"@type", "messages"}, {"messages", {message(80, "second", 3000),
		message(81, "online", -1), message(82, "first", 2000), message(83, "not", 0)}}});
	std::vector<ScheduledMessage> list = scheduled.Sorted();
	CHECK(list.size() == 3 && list[0].id == 82 && list[1].id == 80 && list[2].id == 81);
	CHECK(list[0].preview == "first" && list[0].sendAt == 2000 && list[2].sendAt == 0);
	// A new one, one sent (its scheduled copy deleted), one edited, others' chats.
	CHECK(scheduled.Apply({{"@type", "updateNewMessage"}, {"message", message(84, "new", 2500)}}));
	CHECK(!scheduled.Apply({{"@type", "updateNewMessage"}, {"message", message(85, "plain", 0)}}));
	CHECK(scheduled.Apply({{"@type", "updateDeleteMessages"}, {"chat_id", 5},
		{"message_ids", {82}}, {"is_permanent", true}}));
	CHECK(scheduled.Apply({{"@type", "updateMessageContent"}, {"chat_id", 5}, {"message_id", 80},
		{"new_content", {{"@type", "messageText"}, {"text", {{"@type", "formattedText"},
			{"text", "edited"}}}}}}));
	CHECK(!scheduled.Apply({{"@type", "updateDeleteMessages"}, {"chat_id", 6}, {"message_ids", {80}}}));
	json sent = message(86, "pending sent", 2600);
	CHECK(scheduled.Apply({{"@type", "updateMessageSendSucceeded"}, {"message", sent},
		{"old_message_id", 84}}));
	list = scheduled.Sorted();
	CHECK(list.size() == 3 && list[0].id == 86 && list[1].id == 80 && list[1].preview == "edited");

	json now = request::SendScheduledNow(5, 80);
	CHECK(Str(now, "@type") == "editMessageSchedulingState" && !now.contains("scheduling_state"));
	json moved = request::Reschedule(5, 80, 5000);
	CHECK(Int(moved["scheduling_state"], "send_date") == 5000);
	CHECK(Str(request::ScheduledMessages(5, "s"), "@type") == "getChatScheduledMessages");

	// Polls
	PollDraft poll;
	CHECK(PollProblem(poll, 12, false) == "Enter a question.");
	poll.question = "Lunch?";
	poll.options = {" Pizza ", "", "Soup"};
	CHECK(PollOptions(poll) == std::vector<std::string>({"Pizza", "Soup"}));
	CHECK(PollProblem(poll, 12, false).empty());
	CHECK(PollProblem(poll, 1, false) == "A poll can have at most 1 answers.");
	poll.options = {"Pizza"};
	CHECK(PollProblem(poll, 12, false) == "Enter at least two answers.");
	poll.options = {"Pizza", "Pizza"};
	CHECK(PollProblem(poll, 12, false) == "Each answer must be different.");
	poll.options = {"Pizza", std::string(101, 'x')};
	CHECK(!PollProblem(poll, 12, false).empty());
	poll.options = {"Pizza", "Soup"};
	poll.anonymous = false;
	CHECK(PollProblem(poll, 12, true) == "Polls in channels are anonymous.");
	poll.quiz = true;
	CHECK(PollProblem(poll, 12, false) == "Choose the right answer.");
	poll.correctOption = 1;
	poll.multipleAnswers = true;
	poll.explanation = "Warm";
	CHECK(PollProblem(poll, 12, false).empty());
	json send = request::SendPoll(5, poll, 0, SendOptions());
	const json& content = send["input_message_content"];
	CHECK(Str(content, "@type") == "inputMessagePoll" && !Bool(content, "is_anonymous", true)
		&& Str(content["question"], "text") == "Lunch?" && content["options"].size() == 2
		&& Str(content["options"][1]["text"], "text") == "Soup"
		&& !Bool(content, "allows_multiple_answers", true)
		&& Str(content["type"], "@type") == "inputPollTypeQuiz"
		&& content["type"]["correct_option_ids"] == json({1})
		&& Str(content["type"]["explanation"], "text") == "Warm");
	poll.quiz = false;
	CHECK(Str(request::SendPoll(5, poll, 0, SendOptions())["input_message_content"]["type"],
		"@type") == "inputPollTypeRegular");

	// Places
	double lat = 0, lon = 0;
	CHECK(ParseLocation("48.8584, 2.2945", &lat, &lon) && std::fabs(lat - 48.8584) < 1e-9
		&& std::fabs(lon - 2.2945) < 1e-9);
	CHECK(ParseLocation("-33.8568,151.2153", &lat, &lon) && lat < 0 && lon > 151);
	CHECK(ParseLocation("geo:37.786971,-122.399677", &lat, &lon) && lon < -122);
	CHECK(ParseLocation("geo:0,0?q=51.5007,-0.1246(Big Ben)", &lat, &lon)
		&& std::fabs(lat - 51.5007) < 1e-9);
	CHECK(ParseLocation("https://www.google.com/maps/place/Eiffel+Tower/@48.8583701,2.2944813,17z/data=x",
		&lat, &lon) && std::fabs(lat - 48.8583701) < 1e-9);
	CHECK(ParseLocation("https://maps.google.com/?q=40.6892,-74.0445", &lat, &lon)
		&& std::fabs(lon + 74.0445) < 1e-9);
	CHECK(ParseLocation("https://www.google.com/maps/search/?api=1&query=47.5951%2C-122.3316",
		&lat, &lon) && std::fabs(lat - 47.5951) < 1e-9);
	CHECK(ParseLocation("https://www.openstreetmap.org/?mlat=52.5163&mlon=13.3777#map=17/52.5163/13.3777",
		&lat, &lon) && std::fabs(lon - 13.3777) < 1e-9);
	CHECK(ParseLocation("https://www.openstreetmap.org/#map=15/41.9029/12.4534", &lat, &lon)
		&& std::fabs(lat - 41.9029) < 1e-9 && std::fabs(lon - 12.4534) < 1e-9);
	CHECK(ParseLocation("https://maps.apple.com/?ll=35.6586,139.7454&q=Tokyo%20Tower", &lat, &lon)
		&& std::fabs(lon - 139.7454) < 1e-9);
	CHECK(ParseLocation("https://www.bing.com/maps?cp=55.7539~37.6208&lvl=16", &lat, &lon)
		&& std::fabs(lat - 55.7539) < 1e-9);
	CHECK(!ParseLocation("somewhere nice", &lat, &lon));
	CHECK(!ParseLocation("91, 10", &lat, &lon) && !ParseLocation("10, 181", &lat, &lon));
	CHECK(!ParseLocation("0, 0", &lat, &lon) && !ParseLocation("48.85", &lat, &lon));
	CHECK(!ParseLocation("https://example.com/page?id=5", &lat, &lon));
	// Pasted pictures and captions.
	CHECK(PastedImageExtension("image/png") == "png" && PastedImageExtension("image/jpeg") == "jpg"
		&& PastedImageExtension("image/webp") == "webp" && PastedImageExtension("text/plain").empty()
		&& PastedImageExtension("image/svg+xml").empty());
	CHECK(PastedImageName(2026, 11, 2, 9, 5, 7, "png") == "Pasted image 2026-11-02 09.05.07.png");
	CHECK(CaptionProblem("").empty() && CaptionProblem(std::string(1024, 'x')).empty());
	CHECK(CaptionProblem(std::string(1030, 'x')) == "The caption is 6 characters too long (at most 1024).");
	CHECK(CaptionProblem("\xD0\x91\xD0\xBE", 2).empty());   // characters, not bytes
	CHECK(MapLink(48.8584, 2.2945)
		== "https://www.openstreetmap.org/?mlat=48.858400&mlon=2.294500#map=16/48.858400/2.294500");
	json place = request::SendLocation(5, 48.8584, 2.2945, 0, silent);
	CHECK(Str(place["input_message_content"], "@type") == "inputMessageLocation"
		&& place["input_message_content"]["location"]["latitude"] == 48.8584
		&& Bool(place["options"], "disable_notification"));
}


static std::string
Gzip(const std::string& text)
{
	z_stream stream = {};
	deflateInit2(&stream, 9, Z_DEFLATED, 16 + MAX_WBITS, 8, Z_DEFAULT_STRATEGY);
	std::string out(text.size() + 128, '\0');
	stream.next_in = (Bytef*)text.data();
	stream.avail_in = (uInt)text.size();
	stream.next_out = (Bytef*)&out[0];
	stream.avail_out = (uInt)out.size();
	deflate(&stream, Z_FINISH);
	out.resize(stream.total_out);
	deflateEnd(&stream);
	return out;
}


// The bounding box of every point of a frame's shapes (mattes included).
struct Box { float left = 1e9, top = 1e9, right = -1e9, bottom = -1e9; int contours = 0; };
static void
Bounds(const LottieList& list, Box& box)
{
	for (const LottieItem& item : list) {
		for (const auto& contour : item.shape.contours) {
			box.contours++;
			for (const LottiePoint& p : contour) {
				box.left = std::min(box.left, p.x);
				box.top = std::min(box.top, p.y);
				box.right = std::max(box.right, p.x);
				box.bottom = std::max(box.bottom, p.y);
			}
		}
		if (item.content)
			Bounds(*item.content, box);
	}
}


// Animated stickers: easing, unpacking, keyframes, shapes and their
// paint, transforms and parents, trim paths, mattes and precomps.
static void
TestLottie()
{
	CHECK(std::fabs(BezierEase(0.42f, 0, 0.58f, 1, 0.5f) - 0.5f) < 1e-3f);
	CHECK(std::fabs(BezierEase(0, 0, 1, 1, 0.3f) - 0.3f) < 1e-4f);
	CHECK(BezierEase(0.42f, 0, 1, 1, 0.25f) < 0.25f);           // ease in starts slow
	CHECK(BezierEase(0, 0, 0.58f, 1, 0.25f) > 0.25f);           // ease out starts fast
	CHECK(BezierEase(0.3f, 0.2f, 0.7f, 0.9f, 0) == 0 && BezierEase(0.3f, 0.2f, 0.7f, 0.9f, 1) == 1);

	CHECK(GunzipTgs(Gzip("{\"v\":1}")) == "{\"v\":1}");
	CHECK(GunzipTgs("not gzip").empty());
	CHECK(GunzipTgs(Gzip(std::string(5000, 'x')), 1000).empty());   // too big unpacked

	LottieAnimation bad;
	CHECK(!bad.Load("{}") && !bad.Load("not json") && !bad.Load("{\"layers\":[],\"w\":0}"));

	// A keyframed path whose tangents blow its point count up to 2^63:
	// nothing is drawn, nothing read past the end.
	LottieAnimation tangents;
	CHECK(tangents.Load("{\"fr\":30,\"ip\":0,\"op\":10,\"w\":100,\"h\":100,\"layers\":[{"
		"\"ty\":4,\"ip\":0,\"op\":10,\"ks\":{},\"shapes\":[{\"ty\":\"sh\",\"ks\":{\"k\":["
		"{\"t\":0,\"s\":[{\"v\":[]}],\"e\":[{\"v\":[]}],\"to\":[0,1.22978293e19],"
		"\"ti\":[0,1.22978293e19]},{\"t\":2}]}},{\"ty\":\"fl\",\"c\":{\"k\":[1,0,0]},"
		"\"o\":{\"k\":100}}]}]}"));
	CHECK(tangents.Render(1, 100, 100).empty());
	// 2,000 ellipses under 2,000 fills: each fill collects every ellipse
	// above it, so without a limit a frame is ~768 million points.
	std::string many = "{\"fr\":30,\"ip\":0,\"op\":10,\"w\":512,\"h\":512,\"layers\":[{"
		"\"ty\":4,\"ip\":0,\"op\":10,\"ks\":{},\"shapes\":[";
	for (int i = 0; i < 2000; i++)
		many += "{\"ty\":\"el\",\"p\":{\"k\":[256,256]},\"s\":{\"k\":[500,500]}},";
	for (int i = 0; i < 2000; i++)
		many += std::string(i ? "," : "") + "{\"ty\":\"fl\",\"c\":{\"k\":[1,0,0]},\"o\":{\"k\":100}}";
	many += "]}]}";
	LottieAnimation quadratic;
	CHECK(quadratic.Load(many));
	size_t points = 0;
	for (const LottieItem& item : quadratic.Render(1, 512, 512))
		for (const auto& contour : item.shape.contours)
			points += contour.size();
	CHECK(points > 0 && points <= 2000000);

	// Stickers from strangers: groups nested 200,000 deep load without
	// overflowing the stack, and a precomp that uses itself four times
	// draws in bounded time (4^16 draws a frame before).
	std::string head = "{\"v\":\"5\",\"fr\":30,\"ip\":0,\"op\":30,\"w\":100,\"h\":100,";
	std::string deep = head + "\"layers\":[{\"ty\":4,\"ip\":0,\"op\":30,\"st\":0,\"shapes\":[";
	for (int i = 0; i < 200000; i++)
		deep += "{\"ty\":\"gr\",\"it\":[";
	for (int i = 0; i < 200000; i++)
		deep += "]}";
	deep += "]}]}";
	LottieAnimation nested;
	CHECK(nested.Load(deep));
	nested.Render(0, 100, 100);
	std::string self = "{\"ty\":0,\"refId\":\"a\",\"ip\":0,\"op\":30,\"st\":0}";
	std::string fan = head + "\"assets\":[{\"id\":\"a\",\"layers\":[" + self + "," + self + ","
		+ self + "," + self + "]}],\"layers\":[" + self + "]}";
	LottieAnimation fanned;
	CHECK(fanned.Load(fan));
	auto started = std::chrono::steady_clock::now();
	fanned.Render(0, 100, 100);
	CHECK(std::chrono::steady_clock::now() - started < std::chrono::seconds(1));

	// A 100 × 100 animation: a red square moving right over 30 frames
	// (linear), with a blue circle above it drawn half transparent.
	json linear = {{"x", {1}}, {"y", {1}}};
	json zero = {{"x", {0}}, {"y", {0}}};
	json anim = {{"v", "5.5.2"}, {"fr", 30}, {"ip", 0}, {"op", 30}, {"w", 100}, {"h", 100},
		{"layers", {{{"ty", 4}, {"ind", 1}, {"ip", 0}, {"op", 30}, {"st", 0},
			{"ks", {{"o", {{"a", 0}, {"k", 100}}}, {"r", {{"a", 0}, {"k", 0}}},
				{"p", {{"a", 1}, {"k", {{{"t", 0}, {"s", {20, 50}}, {"i", linear}, {"o", zero}},
					{{"t", 30}, {"s", {80, 50}}}}}}},
				{"a", {{"a", 0}, {"k", {0, 0}}}}, {"s", {{"a", 0}, {"k", {100, 100}}}}}},
			{"shapes", {
				{{"ty", "gr"}, {"it", {
					{{"ty", "el"}, {"p", {{"a", 0}, {"k", {0, 0}}}}, {"s", {{"a", 0}, {"k", {10, 10}}}}},
					{{"ty", "fl"}, {"c", {{"a", 0}, {"k", {0, 0, 1, 1}}}}, {"o", {{"a", 0}, {"k", 50}}}},
					{{"ty", "tr"}, {"p", {{"a", 0}, {"k", {0, 0}}}}, {"a", {{"a", 0}, {"k", {0, 0}}}},
						{"s", {{"a", 0}, {"k", {100, 100}}}}, {"r", {{"a", 0}, {"k", 0}}},
						{"o", {{"a", 0}, {"k", 100}}}}}}},
				{{"ty", "rc"}, {"p", {{"a", 0}, {"k", {0, 0}}}}, {"s", {{"a", 0}, {"k", {20, 20}}}},
					{"r", {{"a", 0}, {"k", 0}}}},
				{{"ty", "fl"}, {"c", {{"a", 0}, {"k", {1, 0, 0, 1}}}}, {"o", {{"a", 0}, {"k", 100}}}}}}}}}};
	LottieAnimation a;
	CHECK(a.Load(anim.dump()));
	CHECK(a.FrameRate() == 30 && a.FrameCount() == 30 && a.Width() == 100);
	LottieList frame = a.Render(15, 200, 200);
	// The red fill (bottom) uses the square and the circle's group above it;
	// the group's own blue fill comes after, on top.
	CHECK(frame.size() == 2);
	CHECK(frame[0].shape.paint.r == 1 && frame[0].shape.paint.b == 0 && frame[0].shape.contours.size() == 2);
	CHECK(frame[1].shape.paint.b == 1 && std::fabs(frame[1].shape.paint.a - 0.5f) < 1e-6f
		&& frame[1].shape.contours.size() == 1 && frame[1].shape.closed[0]);
	// At frame 15 the square is at x = 50, scaled ×2: 80..120.
	Box box;
	Bounds({frame[0]}, box);
	CHECK(std::fabs(box.left - 80) < 0.01f && std::fabs(box.right - 120) < 0.01f
		&& std::fabs(box.top - 80) < 0.01f && std::fabs(box.bottom - 120) < 0.01f);
	Box circle;
	Bounds({frame[1]}, circle);
	CHECK(std::fabs(circle.left - 90) < 0.5f && std::fabs(circle.right - 110) < 0.5f);
	// Before the first keyframe it waits at the start; at 0 it's at x = 20.
	Box start;
	Bounds(a.Render(0, 100, 100), start);
	CHECK(std::fabs(start.left - 10) < 0.01f);
	// Outside the layer's frames nothing is drawn.
	CHECK(a.Render(30, 100, 100).empty());

	// Hold keyframes keep their value; eased ones lag behind linear.
	anim["layers"][0]["ks"]["p"]["k"][0]["h"] = 1;
	LottieAnimation held;
	held.Load(anim.dump());
	Box hold;
	Bounds(held.Render(29, 100, 100), hold);
	CHECK(std::fabs(hold.left - 10) < 0.01f);
	anim["layers"][0]["ks"]["p"]["k"][0].erase("h");
	anim["layers"][0]["ks"]["p"]["k"][0]["o"] = {{"x", {0.42}}, {"y", {0}}};
	anim["layers"][0]["ks"]["p"]["k"][0]["i"] = {{"x", {1}}, {"y", {1}}};
	LottieAnimation eased;
	eased.Load(anim.dump());
	Box ease;
	Bounds(eased.Render(7.5f, 100, 100), ease);
	CHECK(ease.left + 10 < 20 + 15);   // linear would be at x = 35

	// Parenting: a child of layer 1 moves with it; a rotation of 90° turns
	// it round its anchor; opacity isn't inherited.
	json child = anim["layers"][0];
	child["ind"] = 2;
	child["parent"] = 1;
	child["ks"]["p"] = {{"a", 0}, {"k", {0, 30}}};
	child["ks"]["o"] = {{"a", 0}, {"k", 100}};
	child["shapes"] = json::array({anim["layers"][0]["shapes"][1], anim["layers"][0]["shapes"][2]});
	json family = anim;
	family["layers"][0]["ks"]["p"] = {{"a", 0}, {"k", {50, 20}}};
	family["layers"][0]["ks"]["o"] = {{"a", 0}, {"k", 50}};
	family["layers"].push_back(child);
	LottieAnimation f;
	f.Load(family.dump());
	LottieList fam = f.Render(0, 100, 100);
	CHECK(fam.size() == 3);
	// Layers are drawn last first: the child (index 1) is at the bottom.
	Box kid;
	Bounds({fam[0]}, kid);
	CHECK(std::fabs(kid.top - 40) < 0.01f && std::fabs(kid.left - 40) < 0.01f);
	CHECK(fam[0].shape.paint.a == 1 && std::fabs(fam[1].shape.paint.a - 0.5f) < 1e-6f);
	family["layers"][0]["ks"]["r"] = {{"a", 0}, {"k", 90}};
	f.Load(family.dump());
	Box turned;
	Bounds({f.Render(0, 100, 100)[0]}, turned);
	// (0, 30) from the parent at (50, 20), turned 90° clockwise: (20, 20).
	CHECK(std::fabs((turned.left + turned.right) / 2 - 20) < 0.01f
		&& std::fabs((turned.top + turned.bottom) / 2 - 20) < 0.01f);

	// Strokes: width scaled, caps and joins; trim paths keep part of a path.
	json line = {{"ty", "sh"}, {"ks", {{"a", 0}, {"k", {{"c", false}, {"v", {{0, 0}, {100, 0}}},
		{"i", {{0, 0}, {0, 0}}}, {"o", {{0, 0}, {0, 0}}}}}}}};
	json stroke = {{"ty", "st"}, {"c", {{"a", 0}, {"k", {0, 1, 0, 1}}}}, {"o", {{"a", 0}, {"k", 100}}},
		{"w", {{"a", 0}, {"k", 4}}}, {"lc", 1}, {"lj", 3}};
	json trim = {{"ty", "tm"}, {"s", {{"a", 0}, {"k", 25}}}, {"e", {{"a", 0}, {"k", 75}}},
		{"o", {{"a", 0}, {"k", 0}}}, {"m", 1}};
	json lineAnim = anim;
	lineAnim["layers"][0]["ks"]["p"] = {{"a", 0}, {"k", {0, 50}}};
	lineAnim["layers"][0]["shapes"] = {line, trim, stroke};
	LottieAnimation l;
	l.Load(lineAnim.dump());
	LottieList lines = l.Render(0, 200, 200);
	CHECK(lines.size() == 1 && lines[0].shape.paint.kind == LottiePaint::kStroke
		&& lines[0].shape.paint.width == 8 && lines[0].shape.paint.cap == LottiePaint::kButt
		&& lines[0].shape.paint.join == LottiePaint::kBevel && !lines[0].shape.closed[0]);
	Box trimmed;
	Bounds(lines, trimmed);
	CHECK(std::fabs(trimmed.left - 50) < 0.01f && std::fabs(trimmed.right - 150) < 0.01f);
	// An offset past the end wraps round a closed path: two pieces.
	lineAnim["layers"][0]["shapes"] = {anim["layers"][0]["shapes"][1], trim, stroke};
	lineAnim["layers"][0]["shapes"][1]["o"] = {{"a", 0}, {"k", 180}};
	l.Load(lineAnim.dump());
	CHECK(l.Render(0, 100, 100)[0].shape.contours.size() == 2);
	lineAnim["layers"][0]["shapes"][1]["e"] = {{"a", 0}, {"k", 25}};
	lineAnim["layers"][0]["shapes"][1]["o"] = {{"a", 0}, {"k", 0}};
	l.Load(lineAnim.dump());
	CHECK(l.Render(0, 100, 100).empty());   // nothing left to stroke

	// Gradients: stops with their opacity, points transformed.
	json gradient = {{"ty", "gf"}, {"o", {{"a", 0}, {"k", 100}}}, {"r", 2}, {"t", 2},
		{"s", {{"a", 0}, {"k", {0, 0}}}}, {"e", {{"a", 0}, {"k", {10, 0}}}},
		{"g", {{"p", 2}, {"k", {{"a", 0}, {"k", {0, 1, 0, 0, 1, 0, 0, 1, 0, 1, 1, 0.5}}}}}}};
	json gradAnim = anim;
	gradAnim["layers"][0]["ks"]["p"] = {{"a", 0}, {"k", {50, 50}}};
	gradAnim["layers"][0]["shapes"] = {anim["layers"][0]["shapes"][1], gradient};
	LottieAnimation g;
	g.Load(gradAnim.dump());
	LottieList grad = g.Render(0, 100, 100);
	CHECK(grad.size() == 1 && grad[0].shape.paint.gradient == LottiePaint::kRadial
		&& grad[0].shape.paint.evenOdd && grad[0].shape.paint.stops.size() == 2
		&& grad[0].shape.paint.stops[0].r == 1 && grad[0].shape.paint.stops[1].b == 1
		&& grad[0].shape.paint.stops[0].a == 1 && std::fabs(grad[0].shape.paint.stops[1].a - 0.5f) < 1e-6f
		&& std::fabs(grad[0].shape.paint.start.x - 50) < 0.01f
		&& std::fabs(grad[0].shape.paint.end.x - 60) < 0.01f);

	// Track mattes: the layer under a matte layer is drawn through it; the
	// matte layer isn't drawn by itself.
	json matteAnim = gradAnim;
	json matteLayer = anim["layers"][0];
	matteLayer["td"] = 1;
	json content = anim["layers"][0];
	content["tt"] = 1;
	content["ind"] = 2;
	matteAnim["layers"] = {matteLayer, content};
	LottieAnimation mt;
	mt.Load(matteAnim.dump());
	LottieList matted = mt.Render(0, 100, 100);
	CHECK(matted.size() == 1 && matted[0].matte == LottieItem::kAlpha
		&& matted[0].content && matted[0].content->size() == 2
		&& matted[0].matteSource && matted[0].matteSource->size() == 2);

	// Layer masks (not allowed in stickers, but cheap): an added one draws
	// the layer through it, a subtracted one cuts it away.
	json maskPath = {{"a", 0}, {"k", {{"c", true}, {"v", {{0, 0}, {50, 0}, {50, 50}}},
		{"i", {{0, 0}, {0, 0}, {0, 0}}}, {"o", {{0, 0}, {0, 0}, {0, 0}}}}}};
	json masked = gradAnim;
	masked["layers"][0]["masksProperties"] = {{{"mode", "a"}, {"pt", maskPath},
		{"o", {{"a", 0}, {"k", 100}}}}};
	LottieAnimation mk;
	mk.Load(masked.dump());
	LottieList maskedFrame = mk.Render(0, 100, 100);
	CHECK(maskedFrame.size() == 1 && maskedFrame[0].matte == LottieItem::kAlpha
		&& maskedFrame[0].matteSource->size() == 1 && maskedFrame[0].content->size() == 1);
	masked["layers"][0]["masksProperties"][0]["mode"] = "s";
	mk.Load(masked.dump());
	maskedFrame = mk.Render(0, 100, 100);
	CHECK(maskedFrame.size() == 1 && maskedFrame[0].matte == LottieItem::kAlphaInverted);
	masked["layers"][0]["masksProperties"].push_back({{"mode", "a"}, {"pt", maskPath},
		{"o", {{"a", 0}, {"k", 100}}}});
	mk.Load(masked.dump());
	maskedFrame = mk.Render(0, 100, 100);
	CHECK(maskedFrame.size() == 1 && maskedFrame[0].matte == LottieItem::kAlphaInverted
		&& maskedFrame[0].content->size() == 1
		&& (*maskedFrame[0].content)[0].matte == LottieItem::kAlpha);

	// Precompositions: their layers, with the precomp layer's transform and
	// its time offset (the square moving linearly again).
	anim["layers"][0]["ks"]["p"]["k"][0]["o"] = zero;
	json precomp = {{"v", "5.5.2"}, {"fr", 30}, {"ip", 0}, {"op", 30}, {"w", 100}, {"h", 100},
		{"assets", {{{"id", "comp_0"}, {"layers", anim["layers"]}}}},
		{"layers", {{{"ty", 0}, {"refId", "comp_0"}, {"ind", 1}, {"ip", 0}, {"op", 30}, {"st", -15},
			{"w", 100}, {"h", 100},
			{"ks", {{"p", {{"a", 0}, {"k", {0, 10}}}}, {"a", {{"a", 0}, {"k", {0, 0}}}},
				{"s", {{"a", 0}, {"k", {100, 100}}}}, {"o", {{"a", 0}, {"k", 100}}}}}}}}};
	LottieAnimation pc;
	CHECK(pc.Load(precomp.dump()));
	Box inner;
	Bounds(pc.Render(0, 100, 100), inner);
	// Its time is 15 frames ahead (x = 50) and it's 10 lower.
	CHECK(std::fabs(inner.left - 40) < 0.5f && std::fabs(inner.top - 50) < 0.5f);
}


// Highlight-coloured text (names, links) stays readable on any theme.
static void
TestContrast()
{
	using pp::Rgb;
	Rgb white = {255, 255, 255}, black = {0, 0, 0};
	CHECK(std::fabs(pp::ContrastRatio(black, white) - 21) < 0.01);
	CHECK(std::fabs(pp::ContrastRatio(white, white) - 1) < 0.01);
	// Haiku's default highlight on white: unchanged. On the light grey of
	// an incoming bubble (2.5:1): darkened a little, still blue.
	Rgb blue = {102, 152, 203}, grey = {233, 233, 233};
	Rgb got = pp::Readable(blue, white, black);
	CHECK(got.r == 102 && got.g == 152 && got.b == 203);
	got = pp::Readable(blue, grey, black);
	CHECK(pp::ContrastRatio(got, grey) >= 3.0 && got.b > 150 && got.r < 102);
	// A dark theme whose highlight is nearly its background: moved toward
	// the light text colour until it reads, still bluish.
	Rgb darkBg = {40, 44, 52}, darkHi = {60, 70, 90}, lightText = {220, 220, 220};
	got = pp::Readable(darkHi, darkBg, lightText);
	CHECK(pp::ContrastRatio(got, darkBg) >= 3.0);
	CHECK(got.b > got.r);
	// A theme whose text colour is unreadable too: black or white.
	Rgb mid = {128, 128, 128};
	got = pp::Readable(mid, mid, mid);
	CHECK(pp::ContrastRatio(got, mid) >= 3.0);
	// White on a pale highlight badge turns dark.
	Rgb pale = {200, 220, 255};
	got = pp::Readable(white, pale, white);
	CHECK(pp::ContrastRatio(got, pale) >= 3.0);
}


// GIFs as Telegram sends them: silent H.264 MP4 (tests/data/anim.mp4:
// anim.gif through ffmpeg/libx264, 40 × 30, five frames at 5 fps, with
// B-frames; clip.mp4: 320 × 240, 45 frames at 15 fps).
static void
TestMp4()
{
	auto read = [](const char* path) {
		std::ifstream in(path, std::ios::binary);
		std::stringstream data;
		data << in.rdbuf();
		return data.str();
	};
	std::string file = read("tests/data/anim.mp4");
	Mp4Video video;
	CHECK(ParseMp4(file, &video));
	CHECK(video.codec == "avc1" && video.width == 40 && video.height == 30);
	CHECK(video.samples.size() == 5 && video.duration == 1000);
	bool ordered = true, inside = true;
	for (size_t i = 0; i < video.samples.size(); i++) {
		ordered = ordered && video.samples[i].time == (int64_t)i * 200;
		inside = inside && video.samples[i].size > 0
			&& video.samples[i].offset + video.samples[i].size <= file.size();
	}
	CHECK(ordered && inside);
	// avcC starts with version 1; the first picture is length-prefixed.
	CHECK(!video.config.empty() && video.config[0] == 1);
	const Mp4Sample& first = video.samples[0];
	uint32_t nal = (uint8_t)file[first.offset] << 24 | (uint8_t)file[first.offset + 1] << 16
		| (uint8_t)file[first.offset + 2] << 8 | (uint8_t)file[first.offset + 3];
	CHECK(nal > 0 && nal + 4 <= first.size);

	Mp4Video clip;
	CHECK(ParseMp4(read("tests/data/clip.mp4"), &clip));
	CHECK(clip.width == 320 && clip.height == 240 && clip.samples.size() == 45);
	CHECK(clip.duration == 3000);

	// Cut short, garbage, or a WebM: not read.
	CHECK(!ParseMp4(file.substr(0, file.size() / 2), &video));
	CHECK(!ParseMp4("not an mp4 file", &video) && !ParseMp4("", &video));
	CHECK(!ParseMp4(file.substr(0, 40), &video));
	CHECK(!ParseMp4(read("tests/data/sticker.webm"), &video));
	// Sample-to-chunk runs that keep going back to chunk 1: refused at
	// once, not walked (this 880 KB file took 6 s; a 64 MB one, hours).
	{
		auto be = [](uint32_t v) {
			return std::string{(char)(v >> 24), (char)(v >> 16), (char)(v >> 8), (char)v};
		};
		auto box = [&](const char* type, const std::string& content) {
			return be(8 + content.size()) + type + content;
		};
		const uint32_t runs = 40000, chunks = 100000;
		std::string avc(78, '\0');
		avc[25] = 16;
		avc[27] = 16;
		avc += box("avcC", "x");
		std::string sc = be(0) + be(runs);
		for (uint32_t r = 0; r < runs; r++)
			sc += be(r % 2 ? chunks + 1 : 1) + be(0) + be(1);
		std::string co = be(0) + be(chunks) + std::string(4 * chunks, '\0');
		std::string stbl = box("stbl", box("stsd", be(0) + be(1) + box("avc1", avc))
			+ box("stts", be(0) + be(0)) + box("stsz", be(0) + be(1) + be(1))
			+ box("stsc", sc) + box("stco", co));
		std::string mdhd(20, '\0');
		mdhd.replace(12, 4, be(1000));
		std::string mdia = box("mdia", box("hdlr", be(0) + be(0) + "vide" + std::string(12, '\0'))
			+ box("mdhd", mdhd) + box("minf", stbl));
		std::string crafted = box("ftyp", "isom") + box("moov", box("trak", mdia));
		auto start = std::chrono::steady_clock::now();
		CHECK(!ParseMp4(crafted, &video));
		CHECK(std::chrono::steady_clock::now() - start < std::chrono::milliseconds(500));
	}
	// A sample table pointing past the end isn't believed.
	std::string broken = file;
	size_t stco = broken.find("stco");
	CHECK(stco != std::string::npos);
	broken[stco + 12] = '\x7f';
	CHECK(!ParseMp4(broken, &video));
}


// Video stickers: the WebM container's video track, its frames and their
// alpha pictures (tests/data/sticker.webm: 64 × 64 VP9 with alpha, ten
// frames at 10 fps, made with ffmpeg's test pattern).
static void
TestWebm()
{
	std::ifstream in("tests/data/sticker.webm", std::ios::binary);
	std::stringstream data;
	data << in.rdbuf();
	std::string file = data.str();
	CHECK(file.size() > 1000);
	WebmVideo video;
	CHECK(ParseWebm(file, &video));
	CHECK(video.codec == "V_VP9" && video.width == 64 && video.height == 64 && video.alpha);
	CHECK(video.frames.size() == 10);
	CHECK(std::fabs(video.duration - 1000) < 1);
	bool ordered = true, alphas = true;
	for (size_t i = 0; i < video.frames.size(); i++) {
		ordered = ordered && video.frames[i].time == (int64_t)i * 100;
		alphas = alphas && !video.frames[i].alpha.empty() && !video.frames[i].data.empty();
	}
	CHECK(ordered && alphas);
	CHECK(video.frames[0].keyframe);
	// A VP9 keyframe starts with its frame marker (2 bits: 10).
	CHECK(((uint8_t)video.frames[0].data[0] >> 6) == 2);
	// Cut short, it gives what's there; garbage isn't WebM.
	WebmVideo part;
	CHECK(ParseWebm(file.substr(0, file.size() / 2), &part) && part.frames.size() < 10
		&& !part.frames.empty());
	CHECK(!ParseWebm("not a webm file", &part) && !ParseWebm("", &part));
	CHECK(!ParseWebm(file.substr(0, 30), &part));
	// Clusters of unknown size nested 300,000 deep: read, not a stack overflow.
	// (the file's index names the cluster id too: look after the tracks)
	std::string bomb = file.substr(0, file.find("\x1F\x43\xB6\x75", file.find("\x16\x54\xAE\x6B")));
	bomb.replace(bomb.find("\x18\x53\x80\x67") + 4, 8, std::string(1, '\x01') + std::string(7, '\xFF'));
	for (int i = 0; i < 300000; i++)   // and a segment of unknown size to hold them
		bomb += "\x1F\x43\xB6\x75\xFF";
	CHECK(!ParseWebm(bomb, &part));
}


// Scrolling with a finger: following the drag, rubber banding past the
// ends, flicks coasting and slowing, springing back, and touch screens
// told from pointers that only look like tablets.
static void
TestKinetic()
{
	CHECK(RubberBand(0, 500) == 0 && RubberBand(-5, 500) == 0);
	CHECK(RubberBand(10, 500) > 5 && RubberBand(10, 500) < 10);        // almost as far at first
	CHECK(RubberBand(1000, 500) < 500 && RubberBand(100000, 500) < 500); // never past the view
	CHECK(RubberBand(200, 500) - RubberBand(100, 500) < RubberBand(100, 500));  // less and less

	// A list of 0..1000 in a 500 pixel view, at 300: the content follows
	// the finger (dragging up scrolls down).
	KineticScroll k;
	k.SetRange(0, 1000, 500);
	k.Begin(300, 400, 0);
	CHECK(k.Dragging());
	CHECK(k.Drag(350, 0.016) == 350);   // finger up 50: position +50
	CHECK(k.Drag(450, 0.032) == 250);
	// Past the top it stretches less than the finger moves.
	float over = k.Drag(800, 0.2);
	CHECK(over < -40 && over > -100);   // 100 px past the top shows as about 50
	// Released stretched, no flick: it springs back to 0 within a second,
	// without passing it.
	k.Release(0.25);
	CHECK(k.Moving());
	float pos = over;
	bool passed = false;
	double t = 0.25;
	while (k.Step(t += 0.016, &pos) && t < 3)
		passed = passed || pos > 0.5f;
	CHECK(!passed && pos == 0 && t < 1.5);

	// A flick down the list: it carries on, slows, and stops in range.
	k.Begin(300, 400, 10);
	for (int i = 1; i <= 6; i++)
		k.Drag(400 - i * 20, 10 + i * 0.016);   // 20 px a frame: 1250 px/s
	k.Release(10 + 6 * 0.016 + 0.005);
	CHECK(k.Velocity() > 1000 && k.Velocity() < 1500);
	t = 10.1;
	float before = k.Position();
	k.Step(t += 0.016, &pos);
	CHECK(pos > before);
	float speed1 = k.Velocity();
	for (int i = 0; i < 10; i++)
		k.Step(t += 0.016, &pos);
	CHECK(k.Velocity() < speed1);       // slowing down
	while (k.Step(t += 0.016, &pos) && t < 20) {}
	CHECK(!k.Moving() && pos > 600 && pos <= 1000);   // about speed × 0.325 s further

	// A flick that hits the end goes a little past it and comes back.
	k.Begin(950, 400, 30);
	for (int i = 1; i <= 6; i++)
		k.Drag(400 - i * 40, 30 + i * 0.016);
	k.Release(30 + 6 * 0.016 + 0.005);
	float furthest = 0;
	t = 30.1;
	while (k.Step(t += 0.016, &pos) && t < 40)
		furthest = std::max(furthest, pos);
	CHECK(furthest > 1000 && furthest < 1250 && pos == 1000);

	// A finger that stopped before lifting: no flick.
	k.Begin(500, 400, 50);
	k.Drag(300, 50.05);
	k.Release(50.5);
	CHECK(k.Velocity() == 0 && !k.Moving() && k.Position() == 600);

	// Caught while springing back: the drag goes on from the stretch.
	k.Begin(300, 400, 60);
	k.Drag(800, 60.1);
	float stretched = k.Position();
	k.Release(60.2);
	k.Step(60.216, &pos);
	k.Begin(pos, 600, 60.22);
	CHECK(std::fabs(k.Drag(600, 60.23) - pos) < 0.5f);   // no jump
	CHECK(stretched < 0);

	// Touch screens: a tablet-type device that never hovers.
	TouchDetector d;
	CHECK(!d.IsTouch());
	d.Feed(0, 0, 10, 10, true);              // a mouse
	CHECK(!d.IsTouch());
	d.Feed(3, 1, 100, 100, false);           // a finger down…
	d.Feed(3, 1, 100, 140, true);
	d.Feed(3, 0, 100, 140, true);            // …lifted, reported once where it was
	d.Feed(3, 1, 200, 200, false);
	CHECK(d.IsTouch());
	d.Feed(0, 1, 50, 50, false);             // the mouse again: not touch meanwhile
	CHECK(!d.IsTouch());
	d.Feed(3, 1, 60, 60, false);
	CHECK(d.IsTouch());
	// VirtualBox's pointer: a tablet that moves with nothing pressed.
	TouchDetector vm;
	vm.Feed(3, 0, 10, 10, true);
	vm.Feed(3, 0, 20, 12, true);
	vm.Feed(3, 0, 30, 14, true);
	CHECK(vm.IsTouch());                     // not sure yet
	vm.Feed(3, 0, 40, 16, true);
	CHECK(!vm.IsTouch());
	vm.Feed(3, 1, 40, 16, false);
	CHECK(!vm.IsTouch());                    // and stays so
}



static void
TestIgnoreList()
{
	using pp::IgnoreList;
	IgnoreList list;
	const int64_t now = 1000000;
	CHECK(!list.IsIgnored(-100, 7, now));

	list.Ignore(-100, 7, now + 15 * 60, "Ann");   // 15 minutes
	list.Ignore(-100, -55, 0, "Spam channel");    // for good
	list.Ignore(-200, 8, now + 3600, "Bob");      // another chat
	CHECK(list.IsIgnored(-100, 7, now));
	CHECK(!list.IsIgnored(-200, 7, now));          // only in that chat
	CHECK(list.IsIgnored(-100, -55, now + 100 * 365 * 86400LL));
	CHECK(!list.IsIgnored(-100, 7, now + 15 * 60));  // over when the time comes
	CHECK(list.In(-100, now).size() == 2 && list.In(-100, now)[0].name == "Ann");
	CHECK(list.In(-100, now + 15 * 60).size() == 1);
	CHECK(list.NextExpiry() == now + 15 * 60);
	CHECK(list.All(now).size() == 3 && list.All(now)[2].name == "Bob");

	// a new time replaces the old one, and keeps the place in the list
	list.Ignore(-100, 7, now + 86400, "Ann");
	CHECK(list.IsIgnored(-100, 7, now + 3600));
	CHECK(list.In(-100, now)[0].senderKey == 7);
	CHECK(list.NextExpiry() == now + 3600);

	// saved and read back, names with tabs or newlines included
	list.Ignore(-300, 9, 0, "Odd\tname\n");
	IgnoreList back = IgnoreList::Decode(list.Encode() + "junk line\n1\tx\t0\tbad\n");
	CHECK(back.Encode() == list.Encode());
	CHECK(back.In(-300, now)[0].name == "Odd name ");
	CHECK(back.IsIgnored(-200, 8, now) && !back.IsIgnored(-200, 8, now + 3600));

	// times that ran out are forgotten
	CHECK(!list.Prune(now));
	CHECK(list.Prune(now + 3600));
	CHECK(!list.IsIgnored(-200, 8, now) && list.IsIgnored(-100, 7, now));
	CHECK(list.NextExpiry() == now + 86400);
	CHECK(list.Unignore(-100, 7) && !list.Unignore(-100, 7));
	CHECK(list.NextExpiry() == 0);
	CHECK(list.IsIgnored(-100, -55, now) && !list.Empty());
}


static void
TestIgnoredInChatList()
{
	// A group (-100) where Bob (8) is ignored and Ann (7) isn't.
	ChatList list;
	list.Apply(NewChat(-100, "Group", "500"));
	auto message = [](int64_t id, int64_t sender, bool mention) {
		return json{{"@type", "updateNewMessage"}, {"message", {{"id", id},
			{"chat_id", -100}, {"is_outgoing", false}, {"contains_unread_mention", mention},
			{"sender_id", {{"@type", "messageSenderUser"}, {"user_id", sender}}},
			{"content", {{"@type", "messageText"}, {"text", {{"text", "hi"}}}}}}}};
	};
	list.Apply(message(11, 7, false));
	list.Apply(message(12, 8, true));
	list.Apply(message(13, 8, false));
	list.Apply({{"@type", "updateChatReadInbox"}, {"chat_id", -100}, {"unread_count", 3},
		{"last_read_inbox_message_id", 10}});
	list.Apply({{"@type", "updateChatUnreadMentionCount"}, {"chat_id", -100},
		{"unread_mention_count", 1}});
	list.Apply({{"@type", "updateChatLastMessage"}, {"chat_id", -100},
		{"last_message", Field(message(13, 8, false), "message")}, {"positions", json::array()}});

	ChatList::Hidden bob = [](int64_t chat, int64_t sender) { return chat == -100 && sender == 8; };
	ChatList::Hidden ann = [](int64_t chat, int64_t sender) { return chat == -100 && sender == 7; };
	const pp::Chat& chat = *list.Find(-100);
	CHECK(chat.lastSenderKey == 8);
	CHECK(list.VisibleUnread(chat, nullptr) == 3);
	CHECK(list.VisibleUnread(chat, bob) == 1);   // only Ann's
	CHECK(list.VisibleMentions(chat, bob) == 0);
	CHECK(list.LastHidden(chat, bob) && !list.LastHidden(chat, ann));
	CHECK(list.UnreadChats(bob) == 1 && list.UnreadChats() == 1);

	// read up to Ann's message: nothing visible left, Bob's don't count
	list.Apply({{"@type", "updateChatReadInbox"}, {"chat_id", -100}, {"unread_count", 2},
		{"last_read_inbox_message_id", 11}});
	CHECK(list.VisibleUnread(*list.Find(-100), bob) == 0);
	CHECK(list.UnreadChats(bob) == 0 && list.UnreadChats() == 1);

	// a chat sending as itself: minus its id
	list.Apply({{"@type", "updateChatLastMessage"}, {"chat_id", -100},
		{"last_message", {{"id", 14}, {"is_outgoing", false},
			{"sender_id", {{"@type", "messageSenderChat"}, {"chat_id", -555}}},
			{"content", {{"@type", "messageText"}, {"text", {{"text", "x"}}}}}}},
		{"positions", json::array()}});
	CHECK(list.Find(-100)->lastSenderKey == 555);
}

int
main()
{
	TestAuthFlow();
	TestChatList();
	TestMissingFields();
	TestSendQueue();
	TestChatHistory();
	TestForumTopics();
	TestTopicUnread();
	TestRepliesAndForwards();
	TestNotifications();
	TestMedia();
	TestVideosAvatarsSending();
	TestPhotosAndStickers();
	TestFormatting();
	TestPresence();
	TestDrafts();
	TestUnreadAndNewer();
	TestLists();
	TestPollsPlaces();
	TestVoice();
	TestChatInfo();
	TestEmojiMessages();
	TestHaikuIcons();
	TestLinks();
	TestPinned();
	TestSponsored();
	TestVoiceRecording();
	TestMentions();
	TestSendingFiles();
	TestUnreadChats();
	TestProfile();
	TestAvailableReactions();
	TestQrLogin();
	TestSecretChats();
	TestContacts();
	TestCompose();
	TestLottie();
	TestWebm();
	TestMp4();
	TestContrast();
	TestKinetic();
	TestIgnoreList();
	TestIgnoredInChatList();
	if (sFailures) {
		std::fprintf(stderr, "%d check(s) failed\n", sFailures);
		return EXIT_FAILURE;
	}
	std::puts("all core tests passed");
	return EXIT_SUCCESS;
}
