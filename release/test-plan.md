# Test plan: Powergram

Powergram is a network client whose peer is Telegram itself, through
TDLib's MTProto. A fake Telegram is out of reach, so the checks use the real
service without an account: a made-up API key that Telegram rejects.
Never use a real API key or phone number in a release test.

## Fixtures

None. The guest needs internet access (VirtualBox NAT is enough).

The made-up key, written into the guest as the import file:

    api_id=12345
    api_hash=0123456789abcdef0123456789abcdef

## Fresh state

Haiku: `rm -rf ~/config/settings/Powergram ~/config/settings/PaperPlane`
(settings, the API key, TDLib's database, under the app's current and
earlier names). Delete them again after the test. Quit WebPositive.

## Building on haiku-b6-test

Its `/boot` volume is nearly full; `/Data` has room. TDLib is needed at build
time only (static libraries), so extract it instead of installing it:

    mkdir -p /Data/powergram-sdk/tdlib && cd /Data/powergram-sdk
    curl -fsSLO https://eu.hpkg.haiku-os.org/haikuports/r1beta6/x86_64/current/packages/tdlib-0.0.20260718-2-x86_64.hpkg
    package extract -C tdlib tdlib-0.0.20260718-2-x86_64.hpkg
    # Voice recording: Opus and OGG headers (the libraries come with Haiku).
    for p in opus_devel-1.3.1-2 libogg_devel-1.3.6-2; do
        curl -fsSLO https://eu.hpkg.haiku-os.org/haikuports/r1beta6/x86_64/current/packages/$p-x86_64.hpkg
        mkdir -p av && package extract -C av $p-x86_64.hpkg
    done
    # Their develop/lib links point at ../../lib, which only exists once
    # installed: point that at the system's copies (Haiku ships the libraries).
    mkdir -p av/lib
    ln -sf /boot/system/lib/libopus.so.0.8.0 /boot/system/lib/libogg.so.0.8.6 av/lib/
    CXXFLAGS="-I/Data/powergram-sdk/tdlib/develop/headers -I/Data/powergram-sdk/av/develop/headers" \
    LDFLAGS="-L/Data/powergram-sdk/tdlib/develop/lib -L/Data/powergram-sdk/av/develop/lib" TMPDIR=/Data/tmp \
        sh packaging/build-hpkg.sh

## Feature checks

### settings-moved

Steps: with the fresh state, create `~/config/settings/PaperPlane/tdlib/marker`
(the app's settings folder from when it was called Paper Plane), then start
Powergram.

PASS when: `~/config/settings/Powergram/tdlib/marker` exists and
`~/config/settings/PaperPlane` doesn't (the folder, with any login in it,
moved over).

### browser-opens

Steps: the same start (no API key saved).

PASS when: within 10 s a WebPositive process runs with the URL
`https://my.telegram.org/apps` (`ps` shows it). Then quit WebPositive.

### api-key-screen

Steps: the same start, with WebPositive quit.

PASS when: OCR of the screen shows "Telegram API key" (the first page of the
login window), and the app's log is empty apart from the browser's own
console lines. The browser Powergram opens inherits its output: WebPositive
prints `Create <n>:<n>` and `MESSAGE <url>…` lines, NetPlus (VitruvianOS)
`[vos:INF]`, `WPEWebProcess` and `url text BView::_InitData()` lines. Those
come from the browser's binary, not Powergram's. On a Linux desktop without a
system tray (the bare Openbox the AppImage is tested on), Powergram's one
`Powergram: no Deskbar or tray for the unread count (…)` notice doesn't count
either. Anything else fails the check.

### telegram-reachable

Steps: quit Powergram; write the made-up key above to
`~/config/settings/Powergram/api_key`; start Powergram. The window shows
"Welcome" with a "Phone number" field (the key was imported and TDLib
started). Type `+999662{p}` (a number in Telegram's old test format; nothing
is sent anywhere but Telegram) and press Enter. The API key page comes back
and opens WebPositive (the first time in this run); quit WebPositive.

PASS when: OCR of the window shows "does not accept this API" (Telegram
answered and rejected the made-up key, and the app showed it on the API key
page), and `~/config/settings/Powergram/api_key` is gone (imported).

### media-download-settings

Haiku only (it needs `hey`; there's no window with the app menu before
logging in). Steps: with the fresh state, start Powergram, quit WebPositive,
then `hey Powergram shst` (kMsgShowSettings) opens Settings.

PASS when: OCR of the Settings window shows "Download media automatically:"
set to "Up to 10 MB" and the boxes "Photos", "Videos and video messages",
"GIFs", "Voice messages" and "Files", with only Photos ticked (look at the
screenshot). Then pick "Never" in that menu: all five boxes are greyed out.

## Haiku-only checks (0.2.21)

Recorded in `haiku.txt` as `CHECK <name> PASS`, not in `FEATURE_CHECKS`:
the gate wants every one of those to pass on Linux too, and these need
Tracker, the Desktop or `hey`. All run logged out, with the fresh state.

### scripting

Steps: start Powergram, quit WebPositive.

PASS when: `hey Powergram getsuites` lists `suite/vnd.powergram` with
UnreadCount, Chat and Message; `hey Powergram get UnreadCount` answers
`"result" (B_INT32_TYPE) : 0`; `hey Powergram get Chat 0` answers
"Powergram is not logged in."

### tracker-addon

Steps: create `/tmp/pgt/note.txt`, open `/tmp/pgt` in Tracker, quit
Powergram, right-click the file, open Add-ons.

PASS when: OCR of the menu shows "Powergram…"; clicking it starts
Powergram (`ps` shows it within 10 s).

### replicant

Steps: `hey Powergram shst` (Settings). The window shows the icon with a
handle and "Drag the handle to the Desktop…"; drag the handle to an empty
part of the Desktop. Quit Powergram, then `hey Tracker quit` and start
`/system/Tracker` again.

PASS when: the icon is on the Desktop after the Tracker restart, with
Powergram not running (look at the screenshot), and
`catattr BEOS:APP_SIG /boot/system/add-ons/Powergram/PowergramDeskbar`
shows `application/x-vnd.powergram-deskbar`. Then remove the replicant
(its handle's menu, Remove replicant).

### tour-and-help

Added in 0.2.22. Steps: start Powergram, quit WebPositive, then
`hey Powergram shtr` (kMsgShowTour; the Help menu is in the main window,
which needs an account).

PASS when: OCR of the tour shows "Telegram, the BeOS way" with Skip and a
blue "Show me around" button with a white paper plane; clicking it shows
"Saved files remember their chat" and "1 of 8"; Next goes through to "Help
is in the Help menu", "8 of 8" and Done; on "Your chats are files", Show me
opens `~/config/settings/Powergram/Chats` in Tracker; on "Scripting with
hey", Show me puts the hey commands on the clipboard. Then
`hey Powergram shhl` opens "Files, Tracker and scripting", a scrolling help
window with headings and the hey commands in a fixed font.

With an account (by hand): on a fresh login the tour appears once, over the
main window and never over the login window, with "Don't show this again"
ticked; Skip, quit and start again: no tour. Help > What's new… brings it
back and Help > Files, Tracker and scripting… opens the help window. On
VitruvianOS the tour has 4 pages, on Linux 2 and no help item.

### file-types

Steps: after Powergram has run once.

PASS when: `~/config/settings/mime_db/application/x-vnd.be.url.tg` and
`x-vnd.powergram-chat` have `META:PREF_APP` (catattr) `application/x-vnd.powergram`,
and `lsindex` lists `Powergram:unread` (made at start; the saved-file
indexes come with the first save, which needs an account).
