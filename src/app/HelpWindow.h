// SPDX-License-Identifier: GPL-3.0-or-later
// Help > "Files, Tracker and scripting…": what Powergram does the BeOS
// way, as the README tells it, for the features this build has.
#pragma once

// What each platform has (App.cpp, SettingsWindow.cpp, the Makefile):
// Haiku and Renku OS have everything; VitruvianOS has Tracker, the chat
// files and tg: links but no Tracker add-on, replicant or hey; Linux
// (Cosmoe) has none of these.
#if !defined(APP_COSMOE) && !defined(APP_VOS)
#	define PG_HAIKU_FEATURES 1   // queries, Tracker add-on, replicant, hey
#endif
#if !defined(APP_COSMOE)
#	define PG_TRACKER_FEATURES 1 // dragging to Tracker, chat files, tg: links
#endif

#ifdef PG_HAIKU_FEATURES
#	define PG_HELP_TITLE "Files, Tracker and scripting"
#else
#	define PG_HELP_TITLE "Files and Tracker"
#endif

// Opens the help window, or brings it to the front.
void ShowHelpWindow();
