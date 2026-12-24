# Powergram

![Powergram: Telegram, native on Haiku. Screenshots of a chat with photos and a round video, Powergram on Linux, the new poll window and a group chat on Haiku, all with made-up chats](docs/hero.png)

A Telegram client for [Haiku](https://www.haiku-os.org),
[Renku OS](https://github.com/RenkuOS/Source) and
[VitruvianOS](https://v-os.dev) (a BeOS-like OS based on Linux), written with
the native Haiku API after the GNOME app [Paper Plane](https://github.com/paper-plane-developers/paper-plane).
It talks to Telegram through [TDLib](https://github.com/tdlib/td), Telegram's
own client library, and keeps Paper Plane's layout: the chat list on the left,
the open chat on the right.

**Preview.** Version 0.2.22 is a preview for Haiku, Renku OS, VitruvianOS and Linux.
From [Releases](https://github.com/idumych/Powergram/releases):

- Haiku and Renku OS (x86_64): `pkgman install ./powergram-0.2.22-1-x86_64.hpkg`
- Renku OS (arm64): `pkgman install ./powergram-0.2.22-1-arm64.hpkg`
- VitruvianOS 0.7 (amd64): `sudo apt install ./powergram_0.2.22-1_amd64.deb`
  (`_arm64.deb` on ARM, untested)
- Linux (x86_64 or aarch64, glibc 2.39 or newer, X11 or Wayland):
  `chmod +x Powergram-0.2.22-x86_64.AppImage && ./Powergram-0.2.22-x86_64.AppImage`
  (`-aarch64` on ARM)

The app was called Paper Plane for Haiku up to 0.1.0; Powergram replaces
that package and keeps your login and settings.

![Powergram with a group chat open](docs/screenshots/haiku-group.png)

## What works

Built and run on Renku OS and Haiku R1/beta6, x86_64. Used with a real
account (0.1.0): logging in, the chat list, reading chats, photos in chats,
sending and editing messages, emoji, stickers and notifications. Everything
added since 0.2.0, and videos, GIFs, round video messages, sending photos and
files, spoilers and self-destructing photos, has only been checked with
made-up data so far.

- Logging in: phone number, code, cloud password, new accounts, or a QR code
  scanned with Telegram on your phone (Settings > Devices > Link Desktop Device)
- Your own API key, entered in the login window: it opens my.telegram.org/apps
  in your browser, and pasting the api_id and api_hash lines fills both fields
- Chat list with profile pictures, unread and mention badges, pinned chats,
  drafts, archived chats and chat folders; right-click to mark read or
  unread, mute, pin, archive or delete
- Groups with topics (forums): a Topic menu under the chat's name shows
  one topic or all messages, each topic with its icon (its emoji, or its
  colour), unread count and an @ for unread mentions, kept up to date as
  messages come and are read, and All messages with the total (which the
  closed menu shows too); a topic opens at its first unread message, and
  what you send (and that you're typing) goes to the topic you're in.
  Chat > New topic, Rename topic and Close topic, where Telegram allows
  you. So far only tried with made-up data, not a real account
- Search: filter the chat list by name, find messages in a chat (Cmd+F, Cmd+G)
- Telegram links and @usernames open in the app: public chats, invite links
  (asking first), links to messages; Chat > Open username or link (Cmd+O);
  a Join button in groups and channels you're not in
- Reading chats: replies, forwards, edits, read ticks, date separators,
  sender pictures in groups, older messages loading as you scroll up; bold,
  italic, code, spoilers and clickable links; opening at the first unread
  message, with a jump-to-latest button; messages of a single emoji shown large
- Selecting text in messages (drag, double- or triple-click) and copying it
- Haiku vector icons (HVIF files) sent in chats, drawn in the message
- Typing, online and "last seen" status and group sizes in the chat header
- Pinned messages: a bar under the chat's name (click to jump, and again for
  the next one); pin and unpin from the message's menu
- Reactions (shown and added; hover one to see who reacted, or the message's
  menu for everyone), forwarding, polls, locations, places and contacts
- Replies: click the quoted message to go to the original
- Ignoring someone in a group, from their message's menu: for 15 minutes, an
  hour, 24 hours or permanently. Their messages there are hidden and don't
  notify; only on this computer, and they aren't told. The chat's menu in the
  list stops it early
- Voice messages, played in the app with a waveform, and recorded: click the
  microphone, then Send (or the microphone again); Escape cancels
- Files and music sent to you, shown with their type's icon, name and size:
  click to open one in its application, or "Save as…" from its menu
- A chat info window: picture, bio or description, members, shared photos
- Your profile (Powergram > Profile): picture, name and bio, and the devices
  logged in to your account, any of which you can log out
- Settings: notifications, message text in notifications, sounds (chosen in
  the Sounds preferences: "Powergram new message", "Powergram private
  message" and "Powergram name mentioned"), text size, where photos and
  videos open, and whether media downloads by itself (Settings > Download
  media automatically: videos, GIFs, files and voice messages in the chat
  you're reading are fetched before you click them, up to the size you
  choose, with a check box for each kind; photos are on by default, and
  when off they show a blurred preview until clicked; stickers always load)
- Touch screens: drag the chat list, chats, pickers and other lists with a
  finger, as on a phone: they keep moving after a flick and stretch at the
  ends (Settings > Scroll by dragging also offers it for the mouse); a tap
  still clicks
- Photos and videos open in their own apps (ShowImage, MediaPlayer) as
  before, or, if Settings say so, in Powergram's viewer: videos play with
  sound, Space or a click pauses, the slider or the arrow keys seek, GIFs
  loop; a button opens the file in its app anyway. The message menu always
  offers both
- Secret chats (Chat > New secret chat): end-to-end encrypted, on this
  computer only; a green padlock in the chat list, a self-destruct timer
  (Chat > Self-destruct timer), notifications without the text, and the
  encryption key in Info as a picture to compare with the other phone
- Photos, videos, GIFs, round video messages and stickers; animated
  stickers play, both Lottie (.tgs, drawn by Powergram itself) and video
  (.webm, with libvpx) ones, in chats and as the first frame in the picker;
  GIFs play by themselves in the chat (with FFmpeg's libavcodec, if it's
  installed, and if Settings > Download media automatically fetches them),
  and a click opens them as usual; spoilers and
  self-destructing photos
- Sending text, photos, videos (MP4 and QuickTime, with their size and
  length), GIFs (as GIFs, which keep moving), files (file panel or drag and
  drop from Tracker) and stickers; several photos and videos at once go as
  an album; replying, editing (a file attached while editing a photo, video
  or file replaces it), deleting, copying
- Formatting what you send, in the official apps' Markdown: `**bold**`,
  `__italic__`, `~~strikethrough~~`, `||spoiler||`, `` `code` ``, ```` ```code
  blocks``` ```` (with a language after the first three backticks) and
  `[text](link)`, in messages and captions; editing a message shows its
  formatting that way again. To send the markers as typed (`__init__.py`),
  right-click Send > Send without formatting, or Save without formatting
  while editing
- Before files go, a Send window shows them (pictures as thumbnails) with a
  caption field; pasting a picture (Alt+V, e.g. copied in ShowImage or a web
  page) or files copied in Tracker into the message box sends them the same way
- Right-click Send to send without sound, schedule the message for a day
  and time, or send it when the other person comes online; Chat > Scheduled
  messages lists them, to send now, reschedule or delete
- Polls and quizzes (Chat > New poll), and locations from coordinates or a
  link copied from a map website (Chat > Send location)
- Contacts and new chats (Chat > New chat, Cmd+N): your contacts with their
  status, searched by name, username or phone number, public chats and
  channels found by name; new groups and channels with the contacts you
  tick; adding a contact by phone number
- Mentions: typing @ in a group suggests its members (Up, Down, Enter or Tab,
  or a click); people without a username are mentioned by name. An "@" button
  with the count goes to your oldest unread mention
- Emoji and sticker pickers
- Notifications that follow each chat's mute settings
- A Deskbar icon with the number of unread chats: click it to bring Powergram
  forward, drop files on it to send them to a chat you pick. It stays after
  quitting, to start Powergram; Settings can turn that, or the icon, off
- On Haiku and Renku OS, the BeOS way: saved files that remember their
  message, dragging photos, files, text and people out to Tracker, a Tracker
  add-on, your chats as files with live queries, a Desktop replicant, `tg:`
  links and scripting with `hey`. See
  [Files, Tracker and scripting](#files-tracker-and-scripting-haiku-and-renku-os)
- A Help menu: "Files, Tracker and scripting…" explains these features, and
  "What's new…" is a guided tour of them, shown once after you first log in,
  whose Show me buttons open the folder, window or query each page is about
- Read receipts, typing status and online status sent the way the official
  apps send them, and every request throttled (a few at a time, and a pause
  of up to 30 seconds when Telegram asks to wait)

Not yet: calls.

On Linux, Powergram is the same app built with
[Hokku](https://github.com/idumych/hokku), the Haiku API as a library on X11
and Wayland. What differs there: voice messages and videos open in your
desktop's player (Hokku decodes no Opus or video yet), and videos you send
go as files. Recording voice messages uses the default sound input. Emoji
need the Noto Color Emoji font, which most desktops have. The unread count
needs Hokku's Deskbar or a tray; it hasn't been tried in a desktop's tray
yet.

Emoji on Haiku, Renku OS and VitruvianOS are drawn with Noto Emoji, a
monochrome font, in the text colour (so they suit dark themes too): their
app_server can't draw colour emoji, except Renku OS's recent nightlies,
which use Noto Color Emoji instead when `noto_emoji_color` is installed.
The x86_64 package requires `noto_emoji`; the Renku arm64 and VitruvianOS
packages bring the font themselves, as neither has a package of it.
On VitruvianOS it's read when a session starts: log out and back in once
after installing.

## Files, Tracker and scripting (Haiku and Renku OS)

New in 0.2.21. These use what Haiku inherited from BeOS: attributes on
files, queries, Tracker, replicants and scripting. They were built and tried
logged out (the attributes, the add-on, the replicant, the file types and
`hey`); the parts that need your chats, such as dragging things out of a
chat, haven't been tried with a real account yet.

The same, shorter, is in the app: Help > Files, Tracker and scripting….
Help > What's new… goes through it a page at a time (it also shows itself
once, after you first log in); on VitruvianOS it covers only what's there
(dragging out, the chat files and `tg:` links), on Linux what's new there.

### Saved files remember where they came from

Every file you save from a chat, with the message's Save as… or by
dragging it out, gets attributes saying where it came from:

| Attribute | What it holds |
|---|---|
| `Powergram:chat` | the chat's name |
| `Powergram:from` | who sent it |
| `Powergram:text` | the caption |
| `Powergram:when` | when it was sent |
| `Powergram:chat_id`, `Powergram:message_id` | the message, for going back to it |

The chat and the sender are indexed on the disk you save to, so you can
find files by them:

- in Tracker's Find window (Alt+F), choose "by formula" and type
  `Powergram:from == "Ann*"` (everything Ann sent you) or
  `Powergram:chat == "Haiku app makers"`; Save the query to keep it;
- in Terminal: `query 'Powergram:from == "Ann*"'`, and `listattr -l FILE` to
  see a file's attributes.

To go back to the message, open the file with Powergram (right-click it in
Tracker, Add-ons > Powergram…): it offers Show message or Send to a chat.
The other way round, a message whose file you have saved has Show in
Tracker in its menu (right-click the message): it finds the copy wherever
you have moved or renamed it since, and opens its folder with it selected.

![Terminal: a saved file's attributes, a query finding it by sender, and hey asking Powergram for its unread count and listing its scripting commands](docs/screenshots/haiku-attributes-hey.png)

### Dragging things out of a chat

- **Photos, videos and files:** press on one and drag it to a Tracker
  window or the Desktop. It's saved there under its own name, with the
  attributes above. A click without dragging still opens it.
- **Text:** select some text in a message, then press inside the selection
  and drag. Tracker saves it as a text file named after its first words,
  with the message's attributes; StyledEdit and other applications take it
  as plain text.
- **People:** open a private chat's Info window (Chat > Info…, Alt+I) and
  drag the person's picture to Tracker. That makes a People file with their
  name, username, phone number (if they share it with you) and their t.me
  link, which the People app opens and contact queries find.

### Sending files from Tracker

Select files in Tracker, right-click, and choose Add-ons > Powergram…:
Powergram asks which chat they go to and shows them with a caption field,
as for files dropped on its Deskbar icon. If Powergram isn't running, it
starts.

![Tracker's Add-ons menu with Powergram…](docs/screenshots/haiku-tracker-addon.png)

### Your chats as files

Powergram keeps a small file for each chat of your main list in
`~/config/settings/Powergram/Chats`, the way BeMail keeps mail: the files
are empty, everything is in their attributes, which Powergram updates as
messages come in.

- Open the folder in Tracker and choose Attributes > Telegram chat >
  Unread, Last message and Last message at to see them as columns; click a
  column's title to sort by it.
- Double-click a chat's file to open the chat in Powergram.
- A query finds them anywhere: in the Find window, "by formula",
  `Powergram:unread > 0` lists the chats with something unread, and keeps
  doing so as they change while the window is open. Saved to the Desktop,
  it's a one-click list of what's waiting.

The last message is left out for secret chats, for people you ignore, and
when Settings > "Show the message text in notifications" is off (turning
it off removes the text from the files at once). Logging out deletes the
files; they're also made afresh each time Powergram starts.

![Tracker with Powergram's chat files: the unread count, the last message and its time as columns, sorted by time (made-up chats)](docs/screenshots/haiku-chat-files.png)

### A Desktop replicant

Settings shows the Deskbar icon with a small handle at its lower left
corner. Drag the handle to the Desktop: the icon stays there with the
number of unread chats, also after Powergram quits (a click starts it), and
picks the count up again when Powergram starts. To remove it, right-click
its handle and choose Remove replicant. The handles only show while the
Deskbar menu's "Show replicants" is on.

![The Settings window, and the replicant dragged from it to the Desktop](docs/screenshots/haiku-replicant.png)

### Telegram links from other applications

`tg:` links (such as `tg://resolve?domain=haiku`) clicked in a browser, a
mail or a document open in Powergram: it makes itself their application
when it first starts, unless one is already set. FileTypes
(`application/x-vnd.Be.URL.tg`) changes that. t.me links clicked
elsewhere still open in your browser.

### Scripting with hey

Powergram answers Haiku's scripting messages, so `hey` and other scripts can
use it while it runs:

| Command | What it does |
|---|---|
| `hey Powergram get UnreadCount` | the number of chats with unread messages, as the Deskbar icon shows |
| `hey Powergram count Chat` | the number of chats in your main list |
| `hey Powergram get Chat 0` | the name of the chat at the top of the list (1 the next, …) |
| `hey Powergram do Chat "Ann Lee"` | opens that chat (names ignore case) |
| `hey Powergram set Message of Chat "Ann Lee" to "On my way"` | sends that text to the chat |
| `hey Powergram getsuites` | lists all of these |

For example, a script that tells you on the command line whether anything
is waiting:

    n=$(hey Powergram get UnreadCount | sed -n 's/.*"result".*: \([0-9]*\) .*/\1/p')
    [ "$n" -gt 0 ] && echo "$n chats with unread messages"

Logged out, the chat commands answer "Powergram is not logged in."

### On VitruvianOS and Linux

Saved files should get the same attributes on VitruvianOS and on Linux
(there as extended attributes), but that hasn't been tried; neither has
queries, a Tracker for the add-on, or the replicant. The chat files are
written on Haiku, Renku OS and VitruvianOS only.

## Screenshots

The real app windows filled with made-up chats (`tests/mockup.cpp`); no real
account appears in them.

![A private chat with a photo, a video and a round video message](docs/screenshots/haiku-media.png)
Photos load blurred first; videos show their length; round video messages are drawn round.

![A spoiler, a sticker and a GIF](docs/screenshots/haiku-media2.png)
Spoilers stay blurred until clicked; WebP stickers keep their transparency.

![The emoji picker](docs/screenshots/haiku-emoji.png)
The emoji picker, recently used first.

![The sticker picker](docs/screenshots/haiku-stickers.png)
The sticker picker: your sets on the left, their stickers on the right.

![Replying to a message](docs/screenshots/haiku-reply.png)
Replying: the message being answered is shown over the entry.

![Voice messages](docs/screenshots/haiku-voice.png)
Voice messages play in the app; the waveform fills as they play.

![Files in a chat](docs/screenshots/haiku-files.png)
Files show their type's icon from Haiku's file types, and their progress while downloading.

![Opening a username, with a Join button](docs/screenshots/haiku-links.png)
Mentions and t.me links open in the app; Cmd+O opens a typed username or link. In a group you're not in, Send becomes Join.

![The Topic menu of a group with topics](docs/screenshots/haiku-topics.png)
Groups with topics: the Topic menu shows each topic with its icon and unread count, or all messages at once.

![A pinned message](docs/screenshots/haiku-pinned.png)
The pinned bar: click to jump to the message, and again for the next one.

![The chat info window](docs/screenshots/haiku-info.png)
Chat info: the description, members and shared photos.

![The Profile window](docs/screenshots/haiku-profile.png)
Your profile, and the devices logged in to your account.

![The New chat window](docs/screenshots/haiku-newchat.png)
New chat (Cmd+N): your contacts, found as you type, and new groups and channels.

![A new poll](docs/screenshots/haiku-poll.png)
A poll or quiz: a new answer field appears as the last one is filled.

![Scheduled messages](docs/screenshots/haiku-scheduled.png)
A chat's scheduled messages, to send now, reschedule or delete.

![The Settings window](docs/screenshots/haiku-settings.png)
Settings apply at once; here the text size is Large. Photos and videos open in their own apps unless you choose Powergram.

![Powergram's video viewer](docs/screenshots/haiku-viewer.png)
Powergram's viewer playing a video, with a button to open it in MediaPlayer instead.

![A secret chat and its encryption key](docs/screenshots/haiku-secret.png)
A secret chat: the padlock in the chat list, and the encryption key to compare with the other phone.

![Logging in with a QR code](docs/screenshots/haiku-qr.png)
Logging in with a QR code (this one is made up).

![Powergram on Linux with the emoji picker open](docs/screenshots/linux-emoji.png)
The same window on Linux (X11), with the emoji picker in Noto Color Emoji.

## Platforms

| Platform | State |
|---|---|
| Renku OS / Haiku R1/beta6, x86_64 | Builds and runs; the package is built in CI on Haiku R1/beta6. The 0.2.21 package was tested on Haiku R1/beta6 in a VM, logged out: the login pages, a made-up key reaching Telegram, the Settings window, `hey`, the Tracker add-on, the replicant surviving a Tracker restart, and the file types and index it registers |
| Renku OS arm64 | Preview. Tested on Renku's arm64 nightly in an emulated machine, booted from a fresh copy of its image (an image boots only once, RenkuOS/Source#480), not on real hardware: installing, the API key page, my.telegram.org opening in WebPositive, a Paper Plane settings folder moving over, a made-up key reaching Telegram and being rejected, and quitting. Built against Renku's arm64 packages, with voice messages, videos and pictures (Opus, libogg and the translators come from its repositories); the package brings the Noto Emoji font, which Renku's arm64 repositories don't have |
| VitruvianOS 0.7, amd64 and arm64 (`.deb`) | Preview. Tested on VitruvianOS 0.7.0 installed onto a 20 GiB disk in a VM: installing with apt, the app signature, a Paper Plane settings folder moving over, the API key page, my.telegram.org opening in NetPlus, a made-up key reaching Telegram and being rejected, and quitting. Voice messages open in the system's player and can't be recorded, and videos, video stickers and the sounds aren't available there. The arm64 package was only checked as a package, never installed or run: there's no working VitruvianOS arm64 machine to test it on |
| Linux, x86_64 and aarch64 (AppImage, built with Hokku) | Preview: the login, the main window and the pickers run under X11 here, and CI starts both AppImages under X11 and Wayland. The 0.2.22 AppImage was tested mounted (as it runs for users) on Ubuntu 24.04 in a VM: the API key page, the text cursor after kerned text, and Hokku's clipboard (pictures and copied files) and X11 file drops with the AppImage's own libraries. Attaching in a chat and drag and drop from a real file manager weren't tried. Voice messages and videos open in the desktop's player |

## Building

On Haiku or Renku OS:

```sh
pkgman install tdlib openssl3_devel zlib_devel opus_devel libogg_devel libvpx_devel
make
./Powergram
```

`sh packaging/build-hpkg.sh` builds the package.

For Renku OS arm64, cross-compiled on Linux against Renku's arm64 packages
(TDLib, OpenSSL and zlib are built for arm64 and linked in; Opus, libogg and
libvpx's headers come from Renku's arm64 ports):

```sh
sh tools/haiku-arm64/make-sysroot.sh ~/.cache/haiku-arm64   # once, ~20 min
. ~/.cache/haiku-arm64/env.sh
sh tools/haiku-arm64/build-deps.sh                          # once, ~15 min
sh packaging/build-hpkg-arm64.sh
```

For VitruvianOS 0.7, against VitruvianOS's own `vos`, `vos-dev` and
`vos-buildtools` packages as a link-time SDK, with TDLib built by
`packaging/appimage/build-tdlib.sh` (release `.deb`s are built by CI in Debian
trixie, `.github/workflows/deb.yml`):

```sh
sh tools/vos-sdk/make-sdk.sh            # downloads and unpacks the SDK into .vos-sdk
. .vos-sdk/sdk/env.sh
TD_ROOT=<TDLib prefix> sh packaging/build-deb.sh
```

On VitruvianOS itself, `sudo apt install vos-dev vos-buildtools` gives the
same headers and tools.

On Linux, with [Hokku](https://github.com/idumych/hokku) installed (or
staged) and TDLib built by `packaging/appimage/build-tdlib.sh`:

```sh
make COSMOE_ROOT=/usr TD_ROOT=<TDLib prefix>
./Powergram
```

`sh packaging/appimage/build-appimage.sh` builds the AppImage (and Hokku and
TDLib, if not given); release AppImages are built by CI on Ubuntu 24.04.

HaikuPorts' TDLib is static only, so it's linked into the app; the result
needs OpenSSL, zlib, Opus, Ogg and `noto_emoji` at run time, which the
x86_64 package requires (pkgman installs them). The arm64 package links
TDLib, OpenSSL and zlib in, requires Opus, libogg and the translators, and
ships Noto Emoji (`third_party/noto-emoji`, SIL Open Font License), as the
VitruvianOS package does.

`make test` runs the core tests (login flow, chat list, history, throttling,
files and download progress, stickers, formatting, presence, voice, chat info,
links and usernames, pinned messages, voice recording, mentions, profile and devices,
QR login, secret chats, contacts and new chats, scheduled messages, polls,
locations, Lottie animations and WebM stickers) on any system with a C++17 compiler, and `make qr-check`
reads the login QR code back with zbarimg.
On Haiku, `make file-saving-test` checks saving received files and
`make voice-record-test` checks the voice message files it records and
`make media-probe-test` what files are sent as (photo, video or document) and
`make video-playback-test` the viewer's video playback (timing, pausing,
seeking, the end, looping, and sound staying with the picture), and
`make formatting-test` the Markdown in sent and edited messages, read by
TDLib, with the main window's Edit and Save (it opens a window for a few
seconds).
`make lottie-render` builds a tool that draws frames of an animated sticker
(`.tgs`, Lottie `.json` or `.webm`) into a PNG.

## Your API key

Telegram wants every client to use an API ID of its own, and this app ships
none. At first start Powergram opens [my.telegram.org](https://my.telegram.org)
in your browser: log in, choose "API development tools", create an app, and
copy its api_id and api_hash into Powergram's window (pasting both lines at
once fills both fields). For scripted setups the key can instead go in a text
file `~/config/settings/Powergram/api_key`:

```
api_id=1234567
api_hash=0123456789abcdef0123456789abcdef
```

Powergram reads that file once, keeps the key in its own settings (readable
only by you) and deletes the file.

`--test-dc` connects to Telegram's test servers instead. Telegram no longer
accepts its `99966…` test numbers there; a test account has to be created
with an official mobile app first.

## Notes for Haiku developers

- HaikuPorts builds TDLib without threads (`TD_THREAD_UNSUPPORTED`), so
  `td_send` and `td_receive` must come from the same thread; `TdClient`
  queues requests for its one TDLib thread.
- `MessageView` sets `B_SCROLL_VIEW_AWARE`: without it `BScrollView` resets
  the scroll range from the view's preferred size whenever its height changes.
- Text is measured once per message with `BFont::GetEscapements`; measuring
  each candidate line with `StringWidth` stalled `app_server`.

## Licence

GPL-3.0-or-later (see `LICENSE`), as Paper Plane. Includes
[nlohmann/json](https://github.com/nlohmann/json) (MIT) in `third_party/`.
