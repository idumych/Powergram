// SPDX-License-Identifier: GPL-3.0-or-later
// The real main window with made-up chats, for screenshots: no TDLib, no
// account, its own signature (so it runs next to Powergram).
//   make mockup && obj/PowergramMockup group|media|emoji|stickers|reply|topics MEDIA_DIR
// (topics: run from the source folder, for tests/data)
// Prints the main window's content frame, for cropping to just it.
#include <Application.h>
#include <Path.h>
#include <File.h>
#include <MessageRunner.h>
#include <TimeFormat.h>
#include <Window.h>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <ctime>
#include <string>
#include <vector>

#include "../src/app/MainWindow.h"
#include "../src/app/SettingsWindow.h"
#include "../src/app/ProfileWindow.h"
#include "../src/app/NewChatWindow.h"
#include "../src/app/ComposeWindows.h"
#include "../src/app/TouchScroll.h"
#include "../src/app/ChatInfoWindow.h"
#include "../src/app/LoginWindow.h"
#include "../src/core/AuthFlow.h"
#include "../src/core/SecretChat.h"
#include "../src/app/Messages.h"
#include "../src/core/ChatHistory.h"
#include "../src/core/Format.h"
#include "../src/core/IgnoreList.h"

namespace {

enum {
	kMsgShowEmoji = 'shem',      // MainWindow's own codes
	kMsgShowStickers = 'shst',
	kMsgReply = 'rply',
	kMsgNextStep = 'next'
};

const int64 kGroup = -1001, kPrivate = 2002, kChannel = -1003;
const int64 kSponsoredId = 1048577;   // the "sponsored" scene's ad
// A secret chat with Mira ("secret", "secretwait" scenes only).
const int64 kSecret = -2000000012LL;

std::string sDir;
std::string sScene;


std::string
Media(const char* name)
{
	return sDir + "/" + name;
}


std::string
ReadFile(const std::string& path)
{
	std::string data;
	if (FILE* f = fopen(path.c_str(), "rb")) {
		char buffer[4096];
		size_t n;
		while ((n = fread(buffer, 1, sizeof(buffer), f)) > 0)
			data.append(buffer, n);
		fclose(f);
	}
	return data;
}


BString
Clock(time_t when)
{
	// The system's short time, as the app shows it.
	BString text;
	BTimeFormat().Format(text, when, B_SHORT_TIME_FORMAT);
	return text;
}


// One history row with every field the window reads (parallel arrays).
struct Row {
	int64 id = 0;
	BString sender, text, time, forward, replySender, replyText, image, emoji, animation;
	int32 animationFormat = 0;
	bool outgoing = false, read = false, pending = false, failed = false;
	bool edited = false, service = false, spoiler = false, secret = false;
	int32 mediaKind = 0, mediaWidth = 0, mediaHeight = 0, duration = 0;
	std::string mini;
	bool showAvatar = false;
	int64 senderKey = 0;
	BString avatar, initials;
	std::vector<pp::Span> spans;
	BString reactions;
	int64 replyTo = 0;
	std::string waveform;
	BString fileName, fileTitle, fileType;
	int64 fileSize = 0, fileDone = -1;
	bool sponsored = false, canReport = false;
	BString button, about;
};


// People ignored through the message menu, as the app keeps them.
static pp::IgnoreList sIgnored;
static int64 sHistoryChat = 0;


void
Add(BMessage& list, const Row& r)
{
	if (!r.outgoing && !r.service
		&& sIgnored.IsIgnored(sHistoryChat, r.senderKey, time(nullptr)))
		return;
	list.AddInt64("id", r.id);
	list.AddString("sender", r.sender);
	list.AddString("text", r.text);
	list.AddString("time", r.time);
	list.AddBool("outgoing", r.outgoing);
	list.AddBool("read", r.read);
	list.AddBool("pending", r.pending);
	list.AddBool("failed", r.failed);
	list.AddBool("edited", r.edited);
	list.AddBool("service", r.service);
	list.AddString("forward", r.forward);
	list.AddString("reply_sender", r.replySender);
	list.AddString("reply_text", r.replyText);
	list.AddInt64("reply_to", r.replyTo);
	list.AddInt32("media_kind", r.mediaKind);
	list.AddString("image", r.image);
	AddBytes(list, "mini", r.mini);
	list.AddInt32("media_w", r.mediaWidth);
	list.AddInt32("media_h", r.mediaHeight);
	list.AddBool("spoiler", r.spoiler);
	list.AddBool("secret", r.secret);
	list.AddString("emoji", r.emoji);
	list.AddString("animation", r.animation);
	list.AddInt32("animation_format", r.animationFormat);
	list.AddInt32("duration", r.duration);
	list.AddBool("show_avatar", r.showAvatar);
	list.AddInt64("sender_key", r.senderKey);
	list.AddString("avatar", r.avatar);
	AddBytes(list, "avatar_mini", "");
	list.AddString("initials", r.initials);
	list.AddString("spans", pp::EncodeSpans(r.spans).c_str());
	list.AddString("reactions", r.reactions);
	AddBytes(list, "waveform", r.waveform);
	list.AddString("file_name", r.fileName);
	list.AddString("file_title", r.fileTitle);
	list.AddString("file_type", r.fileType);
	list.AddInt64("file_size", r.fileSize);
	list.AddInt64("file_done", r.fileDone);
	list.AddBool("sponsored", r.sponsored);
	list.AddString("button", r.button);
	list.AddBool("can_report", r.canReport);
	list.AddString("about", r.about);
}


struct Person {
	const char* name;
	const char* initials;
	int64 key;
	const char* avatar;   // nullptr: initials
};

const Person kMira = {"Mira Okafor", "MO", 11, "avatar0.jpg"};
const Person kJonas = {"Jonas Lindqvist", "JL", 12, "avatar1.jpg"};
const Person kPriya = {"Priya Raman", "PR", 13, nullptr};
const Person kTeo = {"Teo Marchetti", "TM", 14, "avatar3.jpg"};


class MockApp : public BApplication {
public:
	MockApp() : BApplication("application/x-vnd.powergram-mockup") {}

	void ReadyToRun() override
	{
		fMain = new MainWindow(BRect(20, 40, 1000, 740), false,
			{"\xF0\x9F\x91\x8D", "\xF0\x9F\x8E\x89", "\xE2\x9D\xA4", "\xF0\x9F\x98\x82"});
		fMain->Show();
		_SendChats();
		BMessage lists(kMsgChatLists);
		const char* keys[] = {"main", "folder:3", "folder:5", "archive"};
		const char* names[] = {"All chats", "Work", "Family", "Archive"};
		for (int i = 0; i < 4; i++) {
			lists.AddString("key", keys[i]);
			lists.AddString("name", names[i]);
		}
		fMain->PostMessage(&lists);
		snooze(300000);
		BMessage select(kMsgSelectChat);
		bool secretScene = sScene == "secret" || sScene == "secretwait";
		select.AddInt64("id", secretScene ? kSecret
			: sScene == "media" || sScene == "media2" || sScene == "stickers" ? kPrivate
			: sScene == "sponsored" ? kChannel : kGroup);
		fMain->PostMessage(&select);
		BMessage next(kMsgNextStep);
		BMessageRunner::StartSending(this, &next, 1200000, 1);
	}

	// A forum's topics: animated emoji icons (a .webm and a
	// .tgs), colour dots, one closed, unread counts; `open` marked.
	void _SendTopics(int32 open)
	{
		struct { int32 id; const char* name; int32 unread; bool closed; int32 color;
			const char* icon; int32 format; } topics[] = {
			{1, "General", 0, false, 0x6FB9F0, "", 0},
			{2, "Nightly builds", 4, false, 0xFFD67E, "tests/data/sticker.webm", 2},
			{3, "Bug reports", 12, false, 0xFB6F5F, "tests/data/sticker.tgs", 1},
			{4, "Release 0.2.19", 0, true, 0x8EEE98, "", 0},
		};
		BMessage list(kMsgTopics);
		list.AddInt64("chat_id", kGroup);
		list.AddInt32("topic", open);
		list.AddInt32("all_unread", 16);
		list.AddInt32("all_mentions", 1);
		for (const auto& t : topics) {
			list.AddInt32("id", t.id);
			list.AddString("name", t.name);
			list.AddInt32("unread", t.unread);
			list.AddInt32("mentions", t.id == 3 ? 1 : 0);
			list.AddBool("closed", t.closed);
			list.AddInt32("color", t.color);
			BPath icon;
			if (t.icon[0] != '\0')
				icon.SetTo(t.icon, nullptr, true);
			list.AddString("icon", icon.Path() != nullptr ? icon.Path() : "");
			list.AddInt32("icon_format", t.format);
		}
		fMain->PostMessage(&list);
	}

	void MessageReceived(BMessage* message) override
	{
		switch (message->what) {
			case kMsgOpenChat:
			{
				int64 id = message->GetInt64("id", 0);
				_SendHistory(id);
				BMessage status(kMsgChatStatus);
				status.AddInt64("chat_id", id);
				status.AddString("status", id == kGroup ? "Jonas is typing…" : "last seen today at 22:41");
				status.AddBool("active", id == kGroup);
				// "links": looking at a group we aren't in.
				status.AddBool("can_join", sScene == "links" && id == kGroup);
				status.AddBool("can_start_secret", id == kPrivate);
				status.AddBool("can_send_when_online", id == kPrivate);
				if (id == kSecret) {
					status.AddBool("secret", true);
					status.AddString("notice", sScene == "secretwait"
						? "Waiting for Mira Okafor to come online\xE2\x80\xA6" : "");
					status.AddInt32("self_destruct", 30);
				}
				fMain->PostMessage(&status);
				if (sScene == "pinned" && id == kGroup)
					_SendPinned();
				if (sScene == "topics" && id == kGroup)
					_SendTopics(0);
				break;
			}
			case kMsgOpenTopic:
				_SendTopics(message->GetInt32("topic", 0));
				break;
			case kMsgTopicName:
			case kMsgCloseTopic:
				// What the app would send Telegram.
				printf("topic request: %s topic %d name \"%s\" closed %d\n",
					message->what == kMsgTopicName ? "name" : "close",
					(int)message->GetInt32("topic", -1), message->GetString("name", ""),
					(int)message->GetBool("closed", false));
				fflush(stdout);
				break;
			case kMsgNextStep:
				if (sScene == "links")
					fMain->PostMessage(kMsgOpenLinkAsk);
				else if (sScene == "profile")
					PostMessage(kMsgShowProfile);
				else if (sScene == "scheduled" || sScene == "poll" || sScene == "location") {
					BMessage show(sScene == "scheduled" ? kMsgShowScheduled
						: sScene == "poll" ? kMsgShowPoll : kMsgShowLocation);
					show.AddInt64("chat_id", kGroup);
					PostMessage(&show);
				}
				else if (sScene == "newchat" || sScene == "newgroup" || sScene == "newchannel"
					|| sScene == "addcontact") {
					BMessage show(kMsgShowNewChat);
					if (sScene != "newchat")
						show.AddString("what", sScene == "addcontact" ? "contact"
							: sScene == "newgroup" ? "group" : "channel");
					PostMessage(&show);
				}
				else if (sScene == "deskbarfiles") {
					// Two files dropped on the Deskbar item.
					BMessage files(kMsgDeskbarFiles);
					entry_ref ref;
					get_ref_for_path("/boot/home/paper_plane/tests/data/photo.png", &ref);
					files.AddRef("refs", &ref);
					get_ref_for_path("/boot/home/paper_plane/tests/data/clip.mp4", &ref);
					files.AddRef("refs", &ref);
					fMain->PostMessage(&files);
				}
				else if (sScene == "loginqr" || sScene == "loginphone") {
					// The login window showing a QR code for a made-up
					// token (or the phone page, with its QR code button).
					LoginWindow* login = new LoginWindow(false);
					BMessage state(kMsgAuthState);
					bool qr = sScene == "loginqr";
					state.AddInt32("step", (int32)(qr ? pp::AuthStep::OtherDevice
						: pp::AuthStep::Phone));
					state.AddString("link",
						"tg://login?token=MadeUpTokenForTheMockup_NotARealLogin0000000");
					login->PostMessage(&state);
					login->MoveTo(560, 120);
					login->Show();
				}
				else if (sScene == "emoji")
					fMain->PostMessage(kMsgShowEmoji);
				else if (sScene == "stickers")
					fMain->PostMessage(kMsgShowStickers);
				else if (sScene == "settings") {
					// Large text, then the window, as if chosen from it.
					AppSettings large;
					large.textSize = 2;
					BMessage apply(kMsgSettingsChanged);
					large.ToMessage(&apply);
					fMain->PostMessage(&apply);
					SettingsWindow* settings = new SettingsWindow(BMessenger(this), large);
					settings->MoveTo(560, 120);
					settings->Show();
				} else if (sScene == "secret") {
					// The secret chat's info: the key picture, from a
					// made-up key hash.
					ChatInfoWindow* info = new ChatInfoWindow(kSecret);
					BMessage data(kMsgChatInfo);
					data.AddInt64("chat_id", kSecret);
					data.AddString("title", "Mira Okafor");
					data.AddString("initials", "MO");
					data.AddString("status", "last seen today at 22:41");
					data.AddBool("private", true);
					std::string hash;
					for (int i = 0; i < 36; i++)
						hash += (char)(i * 97 + 31);
					std::vector<uint8_t> key = pp::KeyPicture(hash);
					AddBytes(data, "key_picture", std::string(key.begin(), key.end()));
					data.AddString("key_name", "Mira");
					data.AddString("avatar", Media("avatar0.jpg").c_str());
					AddBytes(data, "avatar_mini", "");
					info->PostMessage(&data);
					info->MoveTo(600, 60);
					info->Show();
				} else if (sScene == "info") {
					ChatInfoWindow* info = new ChatInfoWindow(kGroup);
					BMessage data(kMsgChatInfo);
					data.AddInt64("chat_id", kGroup);
					data.AddString("title", "Renku testers");
					data.AddString("initials", "RT");
					data.AddString("status", "6 members");
					data.AddString("about", "Testing Powergram on real hardware. Nightly "
						"builds, logs and screenshots welcome; see the pinned guide.");
					data.AddInt32("member_count", 6);
					for (const char* name : {"Mira Okafor", "Jonas Lindqvist", "Priya Raman",
							"Teo Marchetti", "Lena Hoffmann", "You"})
						data.AddString("member", name);
					const char* photos[] = {"renku.jpg", "avatar1.jpg", "avatar2.jpg",
						"avatar3.jpg", "avatar4.jpg", "avatar5.jpg", "renku.jpg"};
					for (int i = 0; i < 7; i++) {
						data.AddInt64("photo_id", 300 + i);
						data.AddString("photo_path", Media(photos[i]).c_str());
						AddBytes(data, "photo_mini", "");
					}
					AddBytes(data, "avatar_mini", "");
					info->PostMessage(&data);
					info->MoveTo(600, 60);
					info->Show();
				} else if (sScene == "relist") {
					// The list again unchanged, then with two chats moved.
					_SendChats();
					snooze(300000);
					_SendChats(true);
				} else if (sScene == "voice") {
					BMessage progress(kMsgVoiceProgress);
					progress.AddInt64("message_id", 111);
					progress.AddFloat("progress", 0.4f);
					fMain->PostMessage(&progress);
				} else if (sScene == "reply") {
					BMessage reply(kMsgReply);
					reply.AddInt64("message_id", 106);
					fMain->PostMessage(&reply);
				}
				snooze(700000);
				if (fMain->Lock()) {
					BRect f = fMain->Frame();  // content only
					printf("frame %.0f %.0f %.0f %.0f\n", f.left, f.top, f.right, f.bottom);
					fflush(stdout);
					fMain->Unlock();
				}
				break;
			case kMsgSettingsChanged:
				fMain->PostMessage(message);
				break;
			case kMsgShowScheduled:
			{
				// Three made-up scheduled messages, as App would send them.
				ScheduledWindow* window = new ScheduledWindow(BMessenger(this),
					message->GetInt64("chat_id", 0), "Renku testers", fMain->Frame());
				window->Show();
				time_t now = time(nullptr);
				BMessage list(kMsgScheduledList);
				list.AddInt64("id", 901);
				list.AddInt64("send_at", now + 3 * 3600);
				list.AddString("preview", "Reminder: test build tonight");
				list.AddInt64("id", 902);
				list.AddInt64("send_at", now + 86400 + 600);
				list.AddString("preview", "Photo");
				list.AddInt64("id", 903);
				list.AddInt64("send_at", now + 9 * 86400);
				list.AddString("preview", "Happy birthday, Jonas!");
				BMessenger(window).SendMessage(&list);
				break;
			}
			case kMsgScheduledAction:
				printf("scheduled %s %lld at %lld\n", message->GetString("action", ""),
					(long long)message->GetInt64("message_id", 0),
					(long long)message->GetInt64("send_at", 0));
				fflush(stdout);
				break;
			case kMsgScheduledClosed:
				break;
			case kMsgShowPoll:
				(new PollWindow(BMessenger(this), message->GetInt64("chat_id", 0), false, 12,
					fMain->Frame()))->Show();
				break;
			case kMsgSendPoll:
			{
				printf("poll \"%s\"", message->GetString("question", ""));
				const char* option;
				for (int32 i = 0; message->FindString("option", i, &option) == B_OK; i++)
					printf(" [%s]", option);
				printf(" anonymous %d multiple %d quiz %d correct %d explanation \"%s\"\n",
					message->GetBool("anonymous", false), message->GetBool("multiple", false),
					message->GetBool("quiz", false), (int)message->GetInt32("correct", -1),
					message->GetString("explanation", ""));
				fflush(stdout);
				break;
			}
			case kMsgShowLocation:
				(new LocationWindow(BMessenger(this), message->GetInt64("chat_id", 0),
					fMain->Frame()))->Show();
				break;
			case kMsgSendLocation:
				printf("location %.6f %.6f\n", message->GetDouble("latitude", 0),
					message->GetDouble("longitude", 0));
				fflush(stdout);
				break;
			case kMsgShowNewChat:
			{
				// Made-up contacts, as App would send them.
				std::vector<PersonRow> contacts = {
					{201, "Ana Ribeiro", "online", "ana_r", "351910000001"},
					{202, "Bogdan Kovalenko", "last seen today at 09:12", "", "380500000002"},
					{203, "Chen Wei", "last seen recently", "chenwei", "8613800000003"},
					{204, "Dmitri Sokolov", "last seen yesterday at 18:40", "dsokolov", ""},
					{205, "Jonas Berg", "last seen within a week", "", "4670000000005"},
					{206, "Mira Okafor", "online", "mira", "2348000000006"},
					{207, "Weather Bot", "bot", "weatherbot", ""}};
				BString what = message->GetString("what", "");
				BRect frame = fMain->Frame();
				if (what == "group" || what == "channel") {
					(new NewGroupWindow(BMessenger(this), what == "channel", contacts, frame))->Show();
					break;
				}
				if (what == "contact") {
					(new AddContactWindow(BMessenger(this), frame))->Show();
					break;
				}
				NewChatWindow* window = new NewChatWindow(BMessenger(this), frame);
				window->Show();
				BMessage list(kMsgNewChatContacts);
				list.AddBool("loaded", true);
				for (const PersonRow& row : contacts) {
					list.AddInt64("id", row.id);
					list.AddString("name", row.name);
					list.AddString("detail", row.detail);
					list.AddString("username", row.username);
					list.AddString("phone", row.phone);
				}
				BMessenger(window).SendMessage(&list);
				break;
			}
			case kMsgNewChatSearch:
			{
				// Two made-up public chats for anything searched.
				BString query = message->GetString("query", "");
				printf("search public \"%s\"\n", query.String());
				fflush(stdout);
				BMessage found(kMsgNewChatFound);
				found.AddInt32("seq", message->GetInt32("seq", 0));
				found.AddString("query", query);
				found.AddInt64("id", -1001);
				found.AddString("name", "Haiku Fans");
				found.AddString("detail", "1204 members");
				found.AddInt64("id", -1002);
				found.AddString("name", "Haiku News");
				found.AddString("detail", "8811 subscribers");
				message->ReturnAddress().SendMessage(&found);
				break;
			}
			case kMsgNewChatOpen:
				printf("open user %lld chat %lld\n", (long long)message->GetInt64("user_id", 0),
					(long long)message->GetInt64("chat_id", 0));
				fflush(stdout);
				break;
			case kMsgRemoveContact:
				printf("remove contact %lld\n", (long long)message->GetInt64("user_id", 0));
				fflush(stdout);
				break;
			case kMsgCreateGroup:
			{
				printf("create %s \"%s\" \"%s\" members", message->GetBool("channel", false)
					? "channel" : "group", message->GetString("title", ""),
					message->GetString("description", ""));
				int64 id;
				for (int32 i = 0; message->FindInt64("user_id", i, &id) == B_OK; i++)
					printf(" %lld", (long long)id);
				printf("\n");
				fflush(stdout);
				BMessage result(kMsgCreateResult);
				// "Fail" as the name shows how a failure looks.
				result.AddString("text", BString(message->GetString("title", "")) == "Fail"
					? "Could not create it: Too many requests, try again later." : "");
				message->SendReply(&result);
				break;
			}
			case kMsgAddContact:
			{
				printf("add contact \"%s\" \"%s\" \"%s\"\n", message->GetString("phone", ""),
					message->GetString("first", ""), message->GetString("last", ""));
				fflush(stdout);
				BMessage result(kMsgCreateResult);
				result.AddString("text", BString(message->GetString("phone", "")).EndsWith("0000")
					? "Nobody on Telegram has this number." : "");
				message->SendReply(&result);
				break;
			}
			case kMsgNewChatClosed:
				break;
			case kMsgShowProfile:
			{
				// A made-up user and devices, as App would send them.
				ProfileWindow* profile = new ProfileWindow(BMessenger(this));
				profile->Show();
				fProfile = BMessenger(profile);
				BMessage data(kMsgProfileData);
				data.AddInt64("user_id", 99);
				data.AddString("first", "Alex");
				data.AddString("last", "Moreau");
				data.AddString("username", "alex_m");
				data.AddString("bio", "Building things on Haiku");
				data.AddBool("has_photo", true);
				data.AddString("photo", Media("avatar2.jpg").c_str());
				AddBytes(data, "photo_mini", "");
				fProfile.SendMessage(&data);
				BMessage sessions(kMsgProfileSessions);
				struct { int64 id; const char* app; const char* device; const char* where;
					const char* active; bool current; bool unconfirmed; } rows[] = {
					{1, "Powergram 0.2.3", "Haiku, Haiku R1/beta6", "Lisbon, Portugal", "online", true, false},
					{2, "Telegram Android 11.2", "Pixel 8, Android 14", "Lisbon, Portugal", "12 minutes ago", false, false},
					{3, "Telegram Desktop 5.6", "ThinkPad T480, Linux", "Porto, Portugal", "yesterday", false, false},
					{4, "Telegram Web A 10.9", "Firefox, Windows 11", "Madrid, Spain", "Oct 2, 2026", false, true}};
				for (const auto& r : rows) {
					sessions.AddInt64("session_id", r.id);
					sessions.AddString("application", r.app);
					sessions.AddString("device", r.device);
					sessions.AddString("location", r.where);
					sessions.AddString("active", r.active);
					sessions.AddBool("current", r.current);
					sessions.AddBool("unconfirmed", r.unconfirmed);
				}
				fProfile.SendMessage(&sessions);
				break;
			}
			case kMsgProfileSave:
			{
				printf("profile save \"%s\" \"%s\" bio \"%s\"\n", message->GetString("first", ""),
					message->GetString("last", ""), message->GetString("bio", ""));
				fflush(stdout);
				BMessage data(kMsgProfileData);
				data.AddInt64("user_id", 99);
				data.AddString("first", message->GetString("first", ""));
				data.AddString("last", message->GetString("last", ""));
				data.AddString("username", "alex_m");
				data.AddString("bio", message->GetString("bio", ""));
				data.AddBool("has_photo", true);
				data.AddString("photo", Media("avatar2.jpg").c_str());
				AddBytes(data, "photo_mini", "");
				fProfile.SendMessage(&data);
				BMessage result(kMsgProfileResult);
				result.AddString("text", "");
				fProfile.SendMessage(&result);
				break;
			}
			case kMsgTerminateSession:
				printf("log out session %lld\n", (long long)message->GetInt64("session_id", 0));
				fflush(stdout);
				break;
			case kMsgTerminateOthers:
				printf("log out all other sessions\n");
				fflush(stdout);
				break;
			case kMsgProfileRemovePhoto:
				printf("remove photo\n");
				fflush(stdout);
				break;
			case kMsgSendFiles:
			{
				entry_ref ref;
				printf("send files to %lld:", (long long)message->GetInt64("to_chat_id",
					message->GetInt64("chat_id", 0)));
				for (int32 i = 0; message->FindRef("refs", i, &ref) == B_OK; i++)
					printf(" %s", ref.name);
				printf(" caption \"%s\"\n", message->GetString("caption", ""));
				fflush(stdout);
				break;
			}
			case kMsgPinnedClicked:
				fPinnedIndex = (fPinnedIndex + 1) % 2;
				printf("pinned clicked, now %d\n", fPinnedIndex);
				fflush(stdout);
				_SendPinned();
				break;
			case kMsgReact:
				printf("react %s %s to %lld\n", message->GetBool("add", true) ? "add" : "remove",
					message->GetString("emoji", ""), (long long)message->GetInt64("message_id", 0));
				fflush(stdout);
				break;
			case kMsgIgnoreSender:
			case kMsgUnignoreSender:
			{
				int64 chat = message->GetInt64("chat_id", 0);
				int64 sender = message->GetInt64("sender_key", 0);
				if (message->what == kMsgIgnoreSender) {
					int32 seconds = message->GetInt32("seconds", 0);
					sIgnored.Ignore(chat, sender, seconds > 0 ? time(nullptr) + seconds : 0,
						message->GetString("name", ""));
					printf("ignore %s in %lld for %d s\n", message->GetString("name", ""),
						(long long)chat, (int)seconds);
				} else {
					sIgnored.Unignore(chat, sender);
					printf("stop ignoring %lld in %lld\n", (long long)sender, (long long)chat);
				}
				fflush(stdout);
				BMessage list(kMsgIgnoredList);
				for (const pp::IgnoreList::Entry& e : sIgnored.All(time(nullptr))) {
					list.AddInt64("chat_id", e.chatId);
					list.AddInt64("sender_key", e.senderKey);
					list.AddString("name", e.name.c_str());
					list.AddInt64("until", e.until);
				}
				fMain->PostMessage(&list);
				_SendHistory(chat);
				break;
			}
			case kMsgPin:
				printf("%s message %lld\n", message->GetBool("pin", true) ? "pin" : "unpin",
					(long long)message->GetInt64("message_id", 0));
				fflush(stdout);
				break;
			case kMsgMentionSearch:
			{
				// Made-up members; matches on the start of a name or username.
				struct { int64 id; const char* name; const char* username; } members[] = {
					{11, "Mira Okafor", "mira_o"}, {12, "Jonas Lindqvist", "jonas"},
					{13, "Priya Raman", ""}, {14, "Teo Marchetti", "teo_m"},
					{15, "Ana Ruiz", ""}};
				BString query = message->GetString("query", "");
				BMessage results(kMsgMentionResults);
				results.AddInt32("seq", message->GetInt32("seq", 0));
				for (const auto& m : members) {
					BString name(m.name), username(m.username);
					bool match = query.IsEmpty() || name.IFindFirst(query) == 0
						|| username.IFindFirst(query) == 0
						|| name.IFindFirst(BString(" ") << query) > 0;
					if (!match)
						continue;
					results.AddInt64("user_id", m.id);
					results.AddString("name", m.name);
					results.AddString("username", m.username);
				}
				fMain->PostMessage(&results);
				break;
			}
			case kMsgSendText:
			{
				printf("send \"%s\"", message->GetString("text", ""));
				if (message->GetBool("silent", false))
					printf(" silent");
				if (message->GetInt64("send_at", 0) != 0)
					printf(" at %lld", (long long)message->GetInt64("send_at", 0));
				if (message->GetBool("when_online", false))
					printf(" when-online");
				const char* name;
				for (int32 i = 0; message->FindString("mention_name", i, &name) == B_OK; i++)
					printf(" mention %s=%lld", name, (long long)message->GetInt64("mention_user", i, 0));
				printf("\n");
				fflush(stdout);
				break;
			}
			case kMsgShowReply:
				// As App does: the history with the answered message on top.
				printf("show reply %lld in %lld\n", (long long)message->GetInt64("message_id", 0),
					(long long)message->GetInt64("chat_id", 0));
				fflush(stdout);
				fHighlight = message->GetInt64("message_id", 0);
				_SendHistory(kGroup);
				fHighlight = 0;
				break;
			case kMsgJumpToMention:
				printf("jump to mention in %lld\n", (long long)message->GetInt64("chat_id", 0));
				fflush(stdout);
				break;
			case kMsgVoiceRecord:
			{
				// As App answers, frozen at 0:07 with a middling level.
				BString action = message->GetString("action", "");
				printf("record %s chat %lld reply %lld\n", action.String(),
					(long long)message->GetInt64("chat_id", 0),
					(long long)message->GetInt64("reply_to", 0));
				fflush(stdout);
				BMessage state(kMsgVoiceRecordState);
				state.AddBool("recording", action == "start");
				state.AddInt32("seconds", 7);
				state.AddFloat("level", 0.3f);
				fMain->PostMessage(&state);
				break;
			}
			case kMsgOpenLink:
				printf("link %s\n", message->GetString("url", ""));
				fflush(stdout);
				break;
			case kMsgSponsoredClick:
				printf("sponsored click %lld in %lld url \"%s\"%s\n",
					(long long)message->GetInt64("message_id", 0),
					(long long)message->GetInt64("chat_id", 0), message->GetString("url", ""),
					message->GetBool("media", false) ? " media" : "");
				fflush(stdout);
				break;
			case kMsgSponsoredViewed:
				printf("sponsored viewed %lld in %lld\n",
					(long long)message->GetInt64("message_id", 0),
					(long long)message->GetInt64("chat_id", 0));
				fflush(stdout);
				break;
			case kMsgSponsoredReport:
			{
				// As Telegram answers: first a question, then done.
				BString option = message->GetString("option", "");
				printf("sponsored report %lld option \"%s\"\n",
					(long long)message->GetInt64("message_id", 0), option.String());
				fflush(stdout);
				if (!option.IsEmpty())
					break;
				BMessage options(kMsgSponsoredOptions);
				options.AddInt64("chat_id", message->GetInt64("chat_id", 0));
				options.AddInt64("message_id", message->GetInt64("message_id", 0));
				options.AddString("title", "What's wrong with this ad?");
				const char* texts[] = {"I don't like it", "It's misleading", "Something else"};
				for (int i = 0; i < 3; i++) {
					options.AddString("option", BString() << "AQ" << i << "=");
					options.AddString("text", texts[i]);
				}
				fMain->PostMessage(&options);
				break;
			}
			case kMsgJoinChat:
				printf("join chat %lld\n", (long long)message->GetInt64("chat_id", 0));
				fflush(stdout);
				break;
			case kMsgSaveFile:
			case kMsgOpenMedia:
			{
				// What App would get, for checking from the shell.
				entry_ref dir;
				BPath path;
				if (message->FindRef("directory", &dir) == B_OK)
					path.SetTo(&dir);
				printf("%s%s chat %lld message %lld to %s/%s\n",
					message->what == kMsgSaveFile ? "save" : "open",
					message->GetInt32("where", kOpenAsSet) == kOpenInViewer ? " in viewer"
						: message->GetInt32("where", kOpenAsSet) == kOpenInSystemApp ? " in app" : "",
					(long long)message->GetInt64("chat_id", 0),
					(long long)message->GetInt64("message_id", 0),
					path.Path() != nullptr ? path.Path() : "", message->GetString("name", ""));
				fflush(stdout);
				break;
			}
			case kMsgMessageProperties:
			{
				// Everything allowed, for the message menu.
				BMessage props(kMsgMessageProperties);
				props.AddInt64("chat_id", message->GetInt64("chat_id", 0));
				props.AddInt64("message_id", message->GetInt64("message_id", 0));
				for (const char* name : {"can_reply", "can_edit", "can_delete_self",
						"can_delete_all", "can_copy", "can_forward", "can_pin"})
					props.AddBool(name, true);
				// What getMessageAvailableReactions gives for an ordinary
				// group (the heart is the bare U+2764).
				for (const char* emoji : {"\xF0\x9F\x91\x8D", "\xE2\x9D\xA4", "\xF0\x9F\x94\xA5",
						"\xF0\x9F\x98\x82", "\xF0\x9F\x98\xAE", "\xF0\x9F\x98\xA2"})
					props.AddString("reaction", emoji);
				// What App makes of getMessageAddedReactions for message 109.
				if (message->GetInt64("message_id", 0) == 109) {
					for (const char* line : {"\xF0\x9F\x91\x8D\tTeo Marchetti",
							"\xF0\x9F\x91\x8D\tPriya Raman", "\xF0\x9F\x91\x8D\tLena Hoffmann",
							"\xE2\x9D\xA4\tYou"})
						props.AddString("reactor", line);
					props.AddInt32("reactors_more", 0);
				}
				fMain->PostMessage(&props);
				break;
			}
			case kMsgFind:
			{
				if (BString(message->GetString("query", "")).IsEmpty())
					break;
				BMessage result(kMsgFindResult);
				result.AddInt32("index", 0);
				result.AddInt32("count", 3);
				fMain->PostMessage(&result);
				fHighlight = 106;
				_SendHistory(kGroup);
				fHighlight = 0;
				break;
			}
			case kMsgStickerSetsWanted:
			{
				BMessage sets(kMsgStickerSets);
				const char* titles[] = {"Planes", "Smiles", "Haiku friends"};
				for (int i = 0; i < 3; i++) {
					sets.AddInt64("id", i + 1);
					sets.AddString("title", titles[i]);
				}
				fMain->PostMessage(&sets);
				break;
			}
			case kMsgStickerSetWanted:
			{
				BMessage list(kMsgStickers);
				list.AddInt64("set_id", message->GetInt64("set_id", 0));
				for (int i = 0; i < 11; i++) {
					list.AddInt32("file_id", i + 1);
					list.AddInt32("width", 512);
					list.AddInt32("height", 512);
					list.AddString("emoji", "\xF0\x9F\x98\x80");
					std::string sticker = Media(i % 3 == 0 ? "sticker2.webp"
						: i % 3 == 1 ? "sticker0.webp" : "sticker1.webp");
					// The last two: animated, without an image (their first frame).
					bool animated = i >= 9;
					list.AddString("image", animated ? "" : sticker.c_str());
					list.AddString("animation", !animated ? ""
						: i == 9 ? "/boot/home/paper_plane/tests/data/sticker.tgs"
						: "/boot/home/paper_plane/tests/data/sticker.webm");
					list.AddInt32("animation_format", !animated ? 0 : i == 9 ? 1 : 2);
				}
				fMain->PostMessage(&list);
				break;
			}
			default:
				BApplication::MessageReceived(message);
		}
	}

private:
	// swapped: Mira's chat first with a new message, as after an update.
	void _SendChats(bool swapped = false)
	{
		time_t now = time(nullptr);
		struct Chat {
			int64 id;
			const char* title;
			const char* text;
			const char* sender;
			int64 ago;
			int32 unread, mentions;
			bool pinned, read;
			const char* photo;
		} chats[] = {
			{kGroup, "Renku testers", "Nightly build00079 boots on my ThinkPad", "Jonas", 120, 3, 1, true, false, "renku.png"},
			{kPrivate, "Mira Okafor", "Photo", "", 600, 0, 0, true, true, "avatar0.jpg"},
			{kChannel, "Powergram news", "Stickers and emoji have landed", "", 3600, 12, 0, false, false, "plane.jpg"},
			{kSecret, "Mira Okafor", "Photo", "", 1800, 0, 0, false, true, "avatar0.jpg"},
			{2004, "Teo Marchetti", "See you at BeGeistert!", "You", 3 * 3600, 0, 0, false, true, "avatar3.jpg"},
			{2005, "Priya Raman", "The driver builds now", "", 26 * 3600, 0, 0, false, false, nullptr},
			{2006, "Saved Messages", "notes.pdf", "", 2 * 86400, 0, 0, false, false, nullptr},
			{2007, "Jonas Lindqvist", "Sticker", "", 3 * 86400, 0, 0, false, false, "avatar1.jpg"},
			{-1008, "Haiku app makers", "Who has a WebP sample?", "Ana", 4 * 86400, 0, 0, false, false, nullptr},
			{2009, "Lena Hoffmann", "Thanks for the port!", "", 9 * 86400, 0, 0, false, false, "avatar4.jpg"},
			{2010, "Kofi Mensah", "Voice message", "", 20 * 86400, 0, 0, false, false, "avatar5.jpg"},
			{2011, "Sam Ito", "Ok", "You", 40 * 86400, 0, 0, false, true, "avatar2.jpg"},
		};
		if (swapped) {
			std::swap(chats[0], chats[1]);
			chats[0].text = "Here's the new build";
			chats[0].ago = 5;
		}
		BMessage list(kMsgChatList);
		for (const Chat& c : chats) {
			if (c.id == kSecret && sScene != "secret" && sScene != "secretwait")
				continue;
			list.AddInt64("id", c.id);
			list.AddString("title", c.title);
			list.AddString("text", c.text);
			list.AddString("sender", c.sender);
			list.AddInt64("date", now - c.ago);
			list.AddInt32("unread", c.unread);
			list.AddInt32("mentions", c.mentions);
			list.AddBool("pinned", c.pinned);
			list.AddBool("read", c.read);
			list.AddString("typing", c.id == 2004 ? "typing…" : "");
			list.AddString("draft", c.id == 2005 ? "I'll test it tonight and" : "");
			list.AddBool("muted", c.id == kChannel);
			list.AddBool("marked_unread", c.id == 2009);
			list.AddInt32("kind", c.id < 0 && c.id != kSecret ? (c.id == kChannel ? 2 : 1) : 0);
			list.AddBool("secret", c.id == kSecret);
			list.AddString("photo", c.photo != nullptr ? Media(c.photo).c_str() : "");
			AddBytes(list, "photo_mini", "");
		}
		fMain->PostMessage(&list);
	}

	// "pinned": two pinned messages, the bar showing one at a time.
	int fPinnedIndex = 0;
	BMessenger fProfile;
	void _SendPinned()
	{
		BMessage pinned(kMsgPinned);
		pinned.AddInt64("chat_id", kGroup);
		pinned.AddInt64("message_id", fPinnedIndex == 0 ? 108 : 101);
		pinned.AddString("text", fPinnedIndex == 0
			? "Release notes for this week: the guide at https://www.haiku-os.org/guides\nand more"
			: "Has anyone tried the new Powergram build on real hardware?");
		pinned.AddInt32("index", fPinnedIndex);
		pinned.AddInt32("count", 2);
		fMain->PostMessage(&pinned);
	}

	Row _From(const Person& p, int64 id, const char* text, time_t when)
	{
		Row r;
		r.id = id;
		r.sender = p.name;
		r.text = text;
		r.time = Clock(when);
		r.showAvatar = true;
		r.senderKey = p.key;
		r.initials = p.initials;
		if (p.avatar != nullptr)
			r.avatar = Media(p.avatar).c_str();
		return r;
	}

	Row _Mine(int64 id, const char* text, time_t when, bool read = true)
	{
		Row r;
		r.id = id;
		r.text = text;
		r.time = Clock(when);
		r.outgoing = true;
		r.read = read;
		return r;
	}

	Row _Date(const char* text)
	{
		Row r;
		r.text = text;
		r.service = true;
		return r;
	}

	void _SendHistory(int64 chatId)
	{
		time_t now = time(nullptr);
		sHistoryChat = chatId;
		BMessage list(kMsgHistory);
		list.AddInt64("chat_id", chatId);
		list.AddBool("scroll_end", fHighlight == 0);
		if (fHighlight != 0) {
			list.AddInt64("highlight", fHighlight);
			list.AddInt64("scroll_to", fHighlight);
		}

		if (chatId == kGroup) {
			Add(list, _Date("Yesterday"));
			Add(list, _From(kTeo, 101, "Has anyone tried the new Powergram build on real hardware?", now - 86400));
			Row r = _Mine(102, "Running it on my desktop since this morning, no crashes so far", now - 86000);
			Add(list, r);
			Add(list, _Date("Today"));
			r = _From(kMira, 103, "Here's the boot screen on the T480", now - 5400);
			r.mediaKind = 1;
			r.image = Media("renku.jpg").c_str();
			r.mediaWidth = 1920;
			r.mediaHeight = 1080;
			Add(list, r);
			Add(list, _From(kMira, 104, "Nightly build00079, fresh install", now - 5350));
			if (sScene == "unread") {
				Row marker = _Date("Unread messages");
				Add(list, marker);
				list.ReplaceBool("scroll_end", false);
				list.AddInt64("scroll_to", 105);
				list.AddBool("more_below", true);
			}
			r = _From(kJonas, 105, "Nightly build00079 boots on my ThinkPad too", now - 3000);
			r.replySender = "Mira Okafor";
			r.replyText = "Here's the boot screen on the T480";
			r.replyTo = 103;
			Add(list, r);
			r = _From(kJonas, 106, "The WiFi driver picked up my network straight away. "
				"Suspend still doesn't come back, I'll attach the syslog later.", now - 2900);
			r.edited = true;
			Add(list, r);
			r = _From(kPriya, 107, "Release notes for this week", now - 1800);
			r.forward = "Forwarded from Powergram news";
			Add(list, r);
			r = _From(kPriya, 108, "", now - 1700);
			r.mediaKind = 2;
			r.image = Media("sticker2.webp").c_str();
			r.mediaWidth = r.mediaHeight = 512;
			r.sender = "";
			Add(list, r);
			r = _From(kTeo, 111, "Build with make -j4 first, then see the guide at "
				"https://www.haiku-os.org/guides. The release is secret until Friday.", now - 900);
			{
				std::string t = r.text.String();
				auto span = [&](const char* word, uint32_t style, const char* url = "") {
					pp::Span sp;
					sp.start = (int32_t)t.find(word);
					sp.length = (int32_t)strlen(word);
					sp.style = style;
					sp.url = url;
					r.spans.push_back(sp);
				};
				span("make -j4", pp::kCode);
				span("first", pp::kBold);
				span("https://www.haiku-os.org/guides", pp::kLink, "https://www.haiku-os.org/guides");
				span("secret until Friday", pp::kSpoiler);
				span("release", pp::kItalic);
			}
			Add(list, r);
			r = _Mine(109, "Great, thanks everyone! I'll look at suspend next.", now - 600);
			r.reactions = "\xF0\x9F\x91\x8D\t3\t0\tTeo Marchetti, Priya Raman and 1 other\n"
				"\xE2\x9D\xA4\t1\t1\t\n";
			Add(list, r);
			r = _Mine(110, "Sending the logs in a minute", now - 120, false);
			Add(list, r);
			if (sScene == "icon") {
				// A Haiku icon sent as a file, drawn from its HVIF data.
				r = _From(kJonas, 115, "The new app icon", now - 40);
				r.mediaKind = 7;
				r.fileName = "Plane.hvif";
				r.image = Media("Plane.hvif").c_str();
				Add(list, r);
			}
			if (sScene == "links") {
				// A mention and a t.me link, opened in the app.
				r = _From(kJonas, 120, "Ask @mira_o, or see t.me/haiku_apps for the others", now - 40);
				std::string t = r.text.String();
				pp::Span mention;
				mention.start = (int32_t)t.find("@mira_o");
				mention.length = 7;
				mention.style = pp::kLink;
				mention.url = "https://t.me/mira_o";
				r.spans.push_back(mention);
				pp::Span link = mention;
				link.start = (int32_t)t.find("t.me/haiku_apps");
				link.length = 15;
				link.url = "https://t.me/haiku_apps";
				r.spans.push_back(link);
				Add(list, r);
			}
			if (sScene == "files") {
				// Documents and music as cards: one not fetched, one on its
				// way, one downloaded.
				r = _From(kJonas, 116, "The suspend logs from last night", now - 80);
				r.mediaKind = 8;
				r.fileName = r.fileTitle = "syslog-t480-suspend.txt";
				r.fileType = "text/plain";
				r.fileSize = 348 * 1024;
				Add(list, r);
				r = _From(kMira, 117, "", now - 70);
				r.mediaKind = 8;
				r.fileName = r.fileTitle = "Haiku-R1-beta6-release-notes.pdf";
				r.fileType = "application/pdf";
				r.fileSize = 2400 * 1024;
				r.fileDone = 1100 * 1024;
				Add(list, r);
				r = _Mine(118, "Boot chime, for the theme", now - 50);
				r.mediaKind = 8;
				r.fileName = "chime.ogg";
				r.fileTitle = "The Planes \xE2\x80\x93 Boot Chime";
				r.fileType = "audio/ogg";
				r.fileSize = 412 * 1024;
				r.fileDone = r.fileSize;
				r.duration = 7;
				Add(list, r);
				r = _From(kTeo, 119, "", now - 30);
				r.mediaKind = 8;
				r.fileName = r.fileTitle = "powergram-0.2.1-1-x86_64.hpkg";
				r.fileType = "application/x-vnd.haiku-package";
				r.fileSize = 21 * 1024 * 1024;
				Add(list, r);
			}
			if (sScene == "bigemoji") {
				// A message of one emoji, as App passes it on: a sticker with
				// no image, only its emoji.
				r = _Mine(113, "", now - 60);
				r.mediaKind = 2;
				r.emoji = "\xF0\x9F\xA7\x90";
				Add(list, r);
				Add(list, _From(kJonas, 114, "Now it shows up \xF0\x9F\x8E\x89", now - 20));
			}
			if (sScene == "voice") {
				// Made-up waveforms: a few words' worth of rises and falls.
				auto wave = [](int n, int seed) {
					std::string w;
					for (int i = 0; i < n; i++) {
						double v = fabs(sin(i * 0.31 + seed) * sin(i * 0.07 + seed * 2));
						w += (char)std::min(31, (int)(v * 34) + (i % 7 == 0 ? 0 : 2));
					}
					return w;
				};
				r = _From(kJonas, 111, "", now - 90);
				r.mediaKind = 6;
				r.duration = 14;
				r.waveform = wave(100, 1);
				Add(list, r);
				r = _Mine(112, "Short one, from the bus", now - 30);
				r.mediaKind = 6;
				r.duration = 5;
				r.waveform = wave(100, 4);
				Add(list, r);
			}
		} else if (chatId == kChannel && sScene == "sponsored") {
			// A channel's posts and, below the newest, its sponsored message.
			Add(list, _Date("Today"));
			const char* posts[] = {
				"Powergram 0.3 is out: stickers, emoji and voice messages.",
				"Thanks to everyone who sent crash reports this week.",
				"Next up: link previews and bot buttons."};
			for (int i = 0; i < 3; i++) {
				Row r;
				r.id = 301 + i;
				r.text = posts[i];
				r.time = Clock(now - 7200 + i * 1800);
				Add(list, r);
			}
			Row ad;
			ad.id = kSponsoredId;
			ad.sponsored = true;
			ad.sender = "Haiku app makers";
			ad.time = "Sponsored";
			ad.text = "Native apps for Haiku and Renku, built together. Join us at t.me/haiku_apps";
			pp::Span link;
			link.start = (int32_t)std::string(ad.text.String()).find("t.me/haiku_apps");
			link.length = 15;
			link.style = pp::kLink;
			link.url = "https://t.me/haiku_apps";
			ad.spans.push_back(link);
			ad.button = "Join channel";
			ad.canReport = true;
			ad.about = "Haiku app makers, t.me/haiku_apps\n\nAd placed through Telegram Ads";
			Add(list, ad);
		} else if (chatId == kSecret) {
			// A secret chat: what's said stays on the two devices.
			Add(list, _Date("Today"));
			if (sScene == "secret") {
				Add(list, _From(kMira, 401, "Here's the code for the test server", now - 1900));
				Add(list, _Mine(402, "Got it, thanks. I'll delete it after", now - 1850));
			}
		} else {
			// "media": photo, video, round video; "media2" (and the sticker
			// scene): spoiler, sticker, GIF.
			bool first = sScene == "media";
			Add(list, _Date("Today"));
			Row r;
			if (first) {
			r.id = 201; r.time = Clock(now - 7200); r.mediaKind = 1;
			r.image = Media("moon.jpg").c_str(); r.mediaWidth = 1920; r.mediaHeight = 1080;
			r.text = "Took this on the way home";
			Add(list, r);
			r = _Mine(202, "Wow, what a sky", now - 7000);
			Add(list, r);
			r = Row(); r.id = 203; r.time = Clock(now - 6000); r.mediaKind = 3;
			r.image = Media("light.jpg").c_str(); r.mediaWidth = 1280; r.mediaHeight = 720;
			r.duration = 142; r.text = "And a short clip";
			Add(list, r);
			r = _Mine(204, "", now - 5000);
			r.mediaKind = 5; r.image = Media("note.jpg").c_str();
			r.mediaWidth = r.mediaHeight = 384; r.duration = 9;
			Add(list, r);
			} else {
			r = Row(); r.id = 205; r.time = Clock(now - 4000); r.mediaKind = 1;
			r.mini = ReadFile(Media("renku_mini.jpg")); r.mediaWidth = 1920; r.mediaHeight = 1080;
			r.spoiler = true; r.text = "Don't look before the release!";
			Add(list, r);
			r = _Mine(206, "", now - 3000);
			r.mediaKind = 2; r.image = Media("sticker0.webp").c_str();
			r.mediaWidth = r.mediaHeight = 512;
			Add(list, r);
			r = Row(); r.id = 207; r.time = Clock(now - 900); r.mediaKind = 4;
			r.image = Media("light.jpg").c_str(); r.mediaWidth = 1280; r.mediaHeight = 720;
			Add(list, r);
			r = _Mine(208, "Ha, perfect", now - 600);
			Add(list, r);
			// Animated stickers: a Lottie one and a video one (made up,
			// from tests/data).
			r = Row(); r.id = 211; r.time = Clock(now - 550); r.mediaKind = 2;
			r.emoji = "\xE2\x9D\xA4"; r.mediaWidth = r.mediaHeight = 512;
			r.animation = "/boot/home/paper_plane/tests/data/sticker.tgs";
			r.animationFormat = 1;
			Add(list, r);
			r = _Mine(212, "", now - 520);
			r.mediaKind = 2; r.mediaWidth = r.mediaHeight = 512;
			r.animation = "/boot/home/paper_plane/tests/data/sticker.webm";
			r.animationFormat = 2;
			Add(list, r);
			// A poll and a location, as the core renders them.
			pp::json poll = {{"@type", "messagePoll"}, {"poll", {{"question", {{"text", "Release on Friday?"}}},
				{"options", pp::json::array({
					{{"text", {{"text", "Yes"}}}, {"vote_percentage", 67}, {"is_chosen", true}},
					{{"text", {{"text", "Next week"}}}, {"vote_percentage", 33}}})},
				{"total_voter_count", 3}, {"can_see_results", true}}}};
			r = Row(); r.id = 209; r.time = Clock(now - 500);
			r.text = pp::MessageText(poll).c_str();
			Add(list, r);
			pp::json place = {{"@type", "messageLocation"},
				{"location", {{"latitude", 45.4642}, {"longitude", 9.19}}}};
			r = _Mine(210, "", now - 400);
			r.text = pp::MessageText(place).c_str();
			r.spans = pp::FindLinks(r.text.String());
			Add(list, r);
			}
		}
		fMain->PostMessage(&list);
	}

	MainWindow* fMain = nullptr;
	int64 fHighlight = 0;
};

} // namespace


int
main(int argc, char** argv)
{
	sScene = argc > 1 ? argv[1] : "group";
	// POWERGRAM_DRAG_SCROLL=1: drag to scroll with the mouse too (a VM's
	// pointer isn't a touch screen), to try touch scrolling.
	if (const char* drag = getenv("POWERGRAM_DRAG_SCROLL"))
		SetDragScrollMode(atoi(drag));
	sDir = argc > 2 ? argv[2] : "/build/mock-media";
	MockApp app;
	app.Run();
	return 0;
}
