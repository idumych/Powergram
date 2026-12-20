// SPDX-License-Identifier: GPL-3.0-or-later
// Help > "What's new…": a guided tour of what Powergram does the BeOS way.
// A welcome page (Skip, or a paper plane to start), then a page per
// feature this build has, most with a button that shows it.
#pragma once

// Sends the app kMsgTourDone with "don't show" (bool) when it closes.
void ShowTourWindow(bool dontShowAgain);
