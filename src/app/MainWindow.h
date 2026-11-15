// SPDX-License-Identifier: GPL-3.0-or-later
// The main window, laid out like Paper Plane's: the chat list on the left,
// the open chat on the right (header, messages, entry).
#pragma once

#include <Bitmap.h>
#include <Window.h>

#include <map>
#include <memory>
#include <string>
#include <vector>

class BBitmap;
class BButton;
class BFilePanel;
class PinnedBar;
class MentionPopup;
class EmojiWindow;
class StickerWindow;
class BListView;
class BMenu;
class BMenuField;
class BMenuItem;
class BPopUpMenu;
class BStringView;
class BTextControl;
class MessageView;

class MainWindow : public BWindow {
public:
	MainWindow(BRect frame, bool testDc, const std::vector<std::string>& recentEmoji);

	void MessageReceived(BMessage* message) override;
	bool QuitRequested() override;
	void WindowActivated(bool active) override;

private:
	void _UpdateChats(const BMessage* list);
	void _ShowFindBar(bool show);
	void _UpdateHistory(const BMessage* history);
	void _SelectionChanged();
	void _Send(bool silent = false, int64 sendAt = 0, bool whenOnline = false);
	void _ShowMessageMenu(const BMessage* properties);
	// A sponsored message's menu, and the question a report may ask.
	void _ShowSponsoredMenu(int64 id);
	void _ShowSponsoredOptions(const BMessage* options);
	void _StartReply(int64 messageId);
	void _StartEdit(int64 messageId);
	void _CancelCompose();
	// Whether a file can replace this message's photo, video or file.
	bool _CanReplaceMedia(int64 messageId) const;
	void _AskDelete(int64 messageId, bool canSelf, bool canAll);
	void _SelectChat(int64 chatId);
	void _SaveDraft();
	void _ShowChatMenu(int64 chatId, BPoint where);
	void _AskDeleteChat(int64 chatId, const char* title, int32 kind);
	void _SendFiles(const BMessage* message);
	BBitmap* _Avatar(const BMessage* list, int32 index);
	BButton* _IconButton(const char* name, int kind, uint32 what, const char* tip);
	// After a theme change: the icons, and the text already in the fields.
	void _UpdateColors();
	void _InsertEmoji(const char* emoji);

	BListView* fList;
	BPopUpMenu* fListMenu;      // All chats, folders, Archive
	BMenuField* fListField;
	BTextControl* fChatSearch;   // filters the chat list by name
	BMessage fLastChats;         // the last list the app sent, unfiltered
	BView* fFindBar;             // find in chat
	BTextControl* fFindText;
	BStringView* fFindResult;
	BStringView* fTitle;
	BStringView* fSubtitle;     // "online", "Ann is typing…", "128 members"
	BPopUpMenu* fTopicMenu;     // a forum's topics, and All messages
	BMenuField* fTopicField;
	// The open forum topic (0: all messages), for Chat > New topic and the like.
	bool fForum = false;
	int32 fTopic = 0;
	bool fTopicClosed = false;
	BString fTopicName;
	BMenuItem* fNewTopicItem;
	BMenuItem* fRenameTopicItem;
	BMenuItem* fCloseTopicItem;
	void _UpdateTopicItems();
	// Topic icons by file, loaded once (nullptr: couldn't be).
	std::map<std::string, std::unique_ptr<BBitmap>> fTopicIcons;
	const BBitmap* _TopicIcon(const char* path, int32 format);
	MessageView* fMessages;
	BTextControl* fEntry;
	BButton* fSendButton;
	BButton* fAttachButton;
	BButton* fEmojiButton;
	BButton* fStickerButton;
	BButton* fMicButton;
	// Recording a voice message: the bar over the entry says so, Send sends
	// it and Cancel or Escape drops it.
	bool fRecording = false;
	// "@name" suggestions while typing in a group, and the people without
	// a username picked from them (sent as mentions by name).
	MentionPopup* fMentions = nullptr;
	int32 fMentionSeq = 0;
	size_t fMentionAt = 0;
	std::vector<std::pair<std::string, int64>> fMentioned;
	std::vector<size_t> fMentionedAt;   // where each was inserted
	void _UpdateMentionQuery();
	void _ChooseMention(int32 index);
	void _CloseMentions();
public:
	// The entry's key filter: true if it took the key (paging, suggestions).
	bool MentionKey(const char* bytes);
private:
	void _Record(const char* action);
	void _SetRecording(bool recording, int32 seconds, float level);
	EmojiWindow* fEmojiWindow;
	StickerWindow* fStickerWindow;
	std::vector<std::string> fRecentEmoji;
	BFilePanel* fFilePanel;
	BFilePanel* fSavePanel = nullptr;
	// A group or channel we're not in: the Send button joins it.
	bool fCanJoin = false;
	bool fMediaInApp = false;   // photos and videos open in Powergram (settings)
	void _SetCanJoin(bool canJoin);
	// Secret chats that can't be written in yet (or any more).
	bool fWriteBlocked = false;
	void _SetWriteBlocked(bool blocked);
	void _UpdateSecretMenu();
	bool fSecretChat = false;        // the open chat is a secret chat
	bool fCanStartSecret = false;    // … or a private chat one can start from
	bool fCanSendWhenOnline = false; // the other person's exact status is known
	BMenuItem* fPollItem;
	BMenuItem* fLocationItem;
	BMenuItem* fScheduleItem;
	BMenuItem* fScheduledItem;
	int32 fSelfDestruct = 0;         // its timer, seconds
	BMenuItem* fSecretItem;
	BMenu* fSelfDestructMenu;
	// Round chat photos by chat, with what they were made from (the
	// photo's path, or "mini:<id>" for its preview). A chat's old one goes
	// when it changes, once no row draws it.
	struct Avatar {
		std::string key;
		BBitmap* bitmap = nullptr;
	};
	std::map<int64, Avatar> fAvatars;
	std::vector<BBitmap*> fStaleAvatars;
	BView* fComposeBar;         // "Reply to …" / "Edit message", over the entry
	BStringView* fComposeLabel;
	PinnedBar* fPinnedBar;     // the pinned message, under the header
	int64 fOpenChat;
	BMenuItem* fInfoItem;
	BString fShownList = "main";   // "main", "archive", "folder:<id>"
	int64 fReplyTo;
	int64 fEditing;
	BPoint fMenuWhere;
	// People ignored in each chat (from the app's kMsgIgnoredList).
	struct Ignored {
		int64 senderKey;
		BString name;
		int64 until;   // Unix time; 0 for good
	};
	std::map<int64, std::vector<Ignored>> fIgnored;
};
