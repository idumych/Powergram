// SPDX-License-Identifier: GPL-3.0-or-later
// What the main window's message box sends, formatted: the Markdown in it
// read by TDLib (synchronously, td_execute), as the official apps read it,
// with mentions picked from the suggestions kept; and a message to edit,
// turned back into that Markdown for the box.
#pragma once

#include <Message.h>

#include "../core/Markdown.h"

// Typed text as it goes out: a formattedText with the Markdown read and
// `mentions` kept (inserted at the byte offsets `at`); as typed if TDLib
// can't read it, or if `plain`.
pp::json TypedText(const std::string& text, const pp::Mentions& mentions,
	const std::vector<size_t>& at = {}, bool plain = false);

// The mentions in a kMsgSendText or kMsgEditText ("mention_name",
// "mention_user"), and where they were inserted ("mention_at") in `at`.
pp::Mentions MessageMentions(const BMessage* message, std::vector<size_t>* at = nullptr);

// The sendMessage for the main window's kMsgSendText; with "plain", the
// text goes as typed, its Markdown markers included.
pp::json OutgoingText(const BMessage* sendText);
// The edit for its kMsgEditText; `media`: the message is a photo, video or
// file, whose caption is edited, kept above it if `captionAbove`.
pp::json OutgoingEdit(const BMessage* editText, bool media, bool captionAbove);

// kMsgEditDraft for the main window: TDLib's `message` as the box shows it
// for editing (Markdown, and mentions by name).
BMessage EditDraftMessage(const pp::json& message);
