# Powergram, a Telegram client for Haiku.
#   make          build the app (on Haiku/Renku, or on Linux with Cosmoe:
#                 Hokku, the Haiku API as a library; COSMOE_ROOT, and TD_ROOT
#                 for a TDLib install)
#   make test     portable core tests (anywhere with a C++17 compiler)

NAME := Powergram
CXX ?= g++
override CXXFLAGS += -std=c++17 -Wall -Wextra -O2
# The version Telegram shows in the account's device list (App.cpp).
APP_VERSION := $(shell sed -n 's/^VERSION="\(.*\)"/\1/p' haiku-app.env)

CORE_SRCS := src/core/AuthFlow.cpp src/core/ChatList.cpp src/core/ChatHistory.cpp \
	src/core/SendQueue.cpp src/core/Files.cpp src/core/Stickers.cpp \
	src/core/Format.cpp src/core/Presence.cpp src/core/ChatInfo.cpp \
	src/core/Links.cpp src/core/Pinned.cpp src/core/VoiceNote.cpp src/core/Mentions.cpp \
	src/core/Markdown.cpp \
	src/core/Profile.cpp src/core/QrCode.cpp src/core/SecretChat.cpp src/core/Contacts.cpp src/core/Compose.cpp src/core/Lottie.cpp src/core/Webm.cpp src/core/Mp4.cpp src/core/Kinetic.cpp src/core/Contrast.cpp \
	src/core/IgnoreList.cpp \
	src/third_party/qrcodegen/qrcodegen.cpp
APP_SRCS := src/app/App.cpp src/app/TdClient.cpp src/app/Formatting.cpp src/app/Settings.cpp \
	src/app/LoginWindow.cpp src/app/MainWindow.cpp src/app/MessageView.cpp \
	src/app/BitmapUtils.cpp src/app/Icons.cpp src/app/Pickers.cpp src/app/ChatPicker.cpp \
	src/app/SettingsWindow.cpp src/app/VoicePlayer.cpp \
	src/app/ChatInfoWindow.cpp src/app/FileSaving.cpp src/app/ChatFiles.cpp src/app/OpenLinkWindow.cpp \
	src/app/VoiceRecorder.cpp src/app/MentionPopup.cpp src/app/MediaProbe.cpp \
	src/app/AvatarView.cpp src/app/ProfileWindow.cpp src/app/NewChatWindow.cpp src/app/ComposeWindows.cpp \
	src/app/MediaWindow.cpp src/app/VideoPlayback.cpp src/app/LottieRenderer.cpp \
	src/app/StickerPlayer.cpp src/app/WebmPlayer.cpp src/app/Mp4Player.cpp src/app/TouchScroll.cpp src/app/SendFilesWindow.cpp \
	src/app/HelpWindow.cpp src/app/TourWindow.cpp

BUILD := obj
CORE_OBJS := $(CORE_SRCS:%.cpp=$(BUILD)/%.o)
APP_OBJS := $(APP_SRCS:%.cpp=$(BUILD)/%.o)

# TDLib from HaikuPorts ships static libraries only; this is the order its
# CMake targets give (TdStaticTargets.cmake: Td::TdJsonStatic).
TD_LIBS := -ltdjson_static -ltdjson_private -ltdclient -ltdcore -ltdapi \
	-ltdmtproto -ltdnet -ltddb -ltdsqlite -ltde2e -ltdactor -ltdutils \
	-lssl -lcrypto -lz
NET_LIBS := -lnetwork

MIMESET := mimeset
MEDIA_LIBS := -lmedia -lopus -logg
ifneq ($(HAIKU_CROSS),)
  # Renku OS arm64, cross-compiled on Linux (tools/haiku-arm64: . env.sh,
  # then build-deps.sh: TDLib, OpenSSL and zlib static in deps/; Opus, libogg
  # and libvpx's headers from Renku's arm64 ports in ports/).
  # The host mimeset can't read arm64 binaries; the package sets the type.
  override CXXFLAGS += $(HAIKU_CROSS_CFLAGS) -I$(HAIKU_ARM64)/deps/include \
	-I$(HAIKU_ARM64)/ports/develop/headers
  override LDFLAGS += $(HAIKU_CROSS_LDFLAGS) -L$(HAIKU_ARM64)/deps/lib \
	-L$(HAIKU_ARM64)/ports/develop/lib -Wl,-rpath-link=$(HAIKU_ARM64)/ports/lib
  MIMESET := :
endif

# VitruvianOS (V\OS: the Haiku API on Linux, Debian trixie userland), with
# vos-dev's pkg-config file or the link-time SDK's env.sh
# (tools/vos-sdk/make-sdk.sh). V\OS has its own media kit (media2), not
# Haiku's: the stand-ins replace the sound and video parts, as on arm64.
ifeq ($(HAIKU_CROSS)$(filter Haiku,$(shell uname -s)),)
VOS := $(shell pkg-config --exists vos 2>/dev/null && echo 1)
endif
ifneq ($(VOS),)
  override CXXFLAGS += $(shell pkg-config --cflags vos) -DAPP_VOS -fPIC \
	-Wno-multichar -Wno-deprecated-copy
  ifneq ($(TD_ROOT),)
    override CXXFLAGS += -I$(TD_ROOT)/include
    override LDFLAGS += -L$(TD_ROOT)/lib
  endif
  MEDIA_SRCS := src/app/VoicePlayer.cpp src/app/VoiceRecorder.cpp \
	src/app/MediaProbe.cpp src/app/VideoPlayback.cpp src/app/WebmPlayer.cpp
  APP_OBJS := $(patsubst %.cpp,$(BUILD)/%.o,$(filter-out $(MEDIA_SRCS),$(APP_SRCS)) \
	src/app/NoMediaKit.cpp src/app/NoVideoPlayback.cpp)
  NET_LIBS := -lpthread -ldl
endif

COSMOE_ROOT ?= /usr
ifeq ($(HAIKU_CROSS)$(filter Haiku,$(shell uname -s))$(VOS),)
ifneq ($(wildcard $(COSMOE_ROOT)/include/os/app/Application.h),)
  # Linux with Cosmoe (Hokku): the same app on X11 and Wayland.
  COSMOE := 1
  COSMOE_DIRS := config os os/add-ons/graphics os/app os/game os/interface \
	os/kernel os/locale os/media os/net os/storage os/support os/translation \
	os/be_apps/Tracker private/interface private/shared private/support posix
  override CXXFLAGS += -I$(COSMOE_ROOT)/include \
	$(addprefix -I$(COSMOE_ROOT)/include/,$(COSMOE_DIRS)) -DAPP_COSMOE -fPIC -Wno-deprecated-copy -Wno-multichar
  ifneq ($(TD_ROOT),)
    override CXXFLAGS += -I$(TD_ROOT)/include
    override LDFLAGS += -L$(TD_ROOT)/lib
  endif
  # libbe finds Cosmoe's add-ons and data next to itself (the AppImage's lib/).
  COSMOE_RPATH ?= $$ORIGIN/../lib
  NET_LIBS := -lpthread -ldl
  # Hokku's Arch package ships a broken liblocalestub.a: there, pass the
  # object of hokku/src/kits/locale/CatalogStub.cpp as LOCALESTUB.
  LOCALESTUB ?= -llocalestub
endif
endif

ifneq ($(VOS),)
all: $(NAME) $(BUILD)/PowergramDeskbar

# The Deskbar item, an add-on of its own (/system/add-ons/Powergram).
# --no-undefined: a missing symbol fails here, not in Deskbar.
$(BUILD)/PowergramDeskbar: src/deskbar/DeskbarItem.cpp src/app/Messages.h
	@mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) -shared -o $@ src/deskbar/DeskbarItem.cpp $(LDFLAGS) \
		-Wl,--no-undefined $(shell pkg-config --libs vos)

# V\OS keeps the signature both as resources and as attributes; its
# resource tools need absolute paths (packaging/build-deb.sh ships the
# attributes, which dpkg doesn't keep).
$(NAME): $(CORE_OBJS) $(APP_OBJS) $(BUILD)/$(NAME).rsrc
	$(CXX) -o $@ $(CORE_OBJS) $(APP_OBJS) $(LDFLAGS) $(shell pkg-config --libs vos) \
		-ltracker -ltranslation $(TD_LIBS) $(NET_LIBS)
	xres -o $(CURDIR)/$@ $(CURDIR)/$(BUILD)/$(NAME).rsrc
	resattr -O -o $(CURDIR)/$@ $(CURDIR)/$(BUILD)/$(NAME).rsrc

$(BUILD)/$(NAME).rsrc: src/app/Powergram.rdef
	@mkdir -p $(dir $@)
	rc -o $(CURDIR)/$@ $(CURDIR)/$<
else ifneq ($(COSMOE),)
all: $(NAME)

# The Deskbar item is part of the app here (App.cpp's _UpdateDeskbar).
# Hokku's Media Kit decodes no video: the viewer opens videos in the
# system's player.
APP_OBJS := $(patsubst %.cpp,$(BUILD)/%.o,$(filter-out src/app/VideoPlayback.cpp,$(APP_SRCS)) \
	src/app/NoVideoPlayback.cpp src/deskbar/DeskbarItem.cpp)

# Cosmoe reads resources from a .cosmoe_rsrc section linked into the app.
$(NAME): $(CORE_OBJS) $(APP_OBJS) $(BUILD)/$(NAME).rsrc.o
	$(CXX) -o $@ $(CORE_OBJS) $(APP_OBJS) $(BUILD)/$(NAME).rsrc.o $(LDFLAGS) \
		-L$(COSMOE_ROOT)/lib -lbe -ltracker -lmedia $(LOCALESTUB) -lopus -logg $(TD_LIBS) \
		$(NET_LIBS) -Wl,-rpath,'$(COSMOE_RPATH)' -Wl,--export-dynamic

$(BUILD)/$(NAME).rsrc.o: src/app/Powergram.rdef
	@mkdir -p $(BUILD)
	LD_LIBRARY_PATH=$(COSMOE_ROOT)/lib $(COSMOE_ROOT)/bin/rc -o $(BUILD)/$(NAME).rsrc $<
	cd $(BUILD) && ld -r -b binary $(NAME).rsrc -o $(NAME).rsrc.o
	objcopy --rename-section .data=.cosmoe_rsrc --add-section .note.GNU-stack=/dev/null \
		--set-section-flags .note.GNU-stack=noload,readonly $@
else ifneq ($(HAIKU_CROSS)$(filter Haiku,$(shell uname -s)),)
all: $(NAME) $(BUILD)/PowergramDeskbar $(BUILD)/PowergramTracker

# The Deskbar item: an add-on of its own, so Deskbar never loads the app.
# Its own signature, by which the Desktop finds it for the replicant.
$(BUILD)/PowergramDeskbar: src/deskbar/DeskbarItem.cpp src/app/Messages.h \
		src/deskbar/PowergramDeskbar.rdef
	@mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) -fPIC -shared -o $@ src/deskbar/DeskbarItem.cpp $(LDFLAGS) -lbe
	rc -o $(BUILD)/PowergramDeskbar.rsrc src/deskbar/PowergramDeskbar.rdef
	xres -o $@ $(BUILD)/PowergramDeskbar.rsrc
	$(MIMESET) -f $@

# Tracker's Add-ons > Powergram…: hands the selected files to the app.
$(BUILD)/PowergramTracker: src/tracker/TrackerAddOn.cpp src/app/Messages.h
	@mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) -fPIC -shared -o $@ src/tracker/TrackerAddOn.cpp $(LDFLAGS) -lbe
	$(MIMESET) -f $@

# The app at ./Powergram, resources from obj/ (packaging/build-hpkg.sh).
$(NAME): $(CORE_OBJS) $(APP_OBJS) $(BUILD)/$(NAME).rsrc
	$(CXX) -o $@ $(CORE_OBJS) $(APP_OBJS) $(LDFLAGS) -lbe -ltracker -ltranslation -llocalestub $(MEDIA_LIBS) $(TD_LIBS) $(NET_LIBS)
	xres -o $@ $(BUILD)/$(NAME).rsrc
	$(MIMESET) -f $@

# The real main window with made-up chats, for screenshots.
MOCKUP_OBJS := $(filter-out $(BUILD)/src/app/App.o $(BUILD)/src/app/TdClient.o \
	$(BUILD)/src/app/Formatting.o $(BUILD)/src/app/Settings.o, $(APP_OBJS))
mockup: $(BUILD)/PowergramMockup
$(BUILD)/PowergramMockup: $(BUILD)/tests/mockup.o $(CORE_OBJS) $(MOCKUP_OBJS)
	$(CXX) -o $@ $^ -lbe -lmedia -ltracker -ltranslation -llocalestub -lopus -logg -lz

# Markdown in sent and edited messages, through TDLib and the main window.
formatting-test: $(BUILD)/formatting_test
	$(BUILD)/formatting_test
$(BUILD)/formatting_test: $(BUILD)/tests/formatting_test.o $(CORE_OBJS) $(MOCKUP_OBJS) \
		$(BUILD)/src/app/Formatting.o
	$(CXX) -o $@ $^ $(LDFLAGS) -lbe -lmedia -ltracker -ltranslation -llocalestub -lopus -logg \
		$(TD_LIBS) $(NET_LIBS)

# Frames of an animated sticker (.tgs, Lottie .json or .webm) or a GIF's .mp4
# drawn into a PNG.
lottie-render: $(BUILD)/lottie_render
$(BUILD)/lottie_render: $(BUILD)/tests/lottie_render.o $(BUILD)/src/app/LottieRenderer.o \
		$(BUILD)/src/app/StickerPlayer.o $(BUILD)/src/app/WebmPlayer.o \
		$(BUILD)/src/app/Mp4Player.o $(BUILD)/src/core/Lottie.o $(BUILD)/src/core/Webm.o \
		$(BUILD)/src/core/Mp4.o
	$(CXX) -o $@ $^ -lbe -ltranslation -lz

# The entry's icon buttons and a picker with made-up content.
pickers-demo: $(BUILD)/pickers_demo
$(BUILD)/pickers_demo: $(BUILD)/tests/pickers_demo.o $(BUILD)/src/app/Pickers.o \
		$(BUILD)/src/app/BitmapUtils.o $(BUILD)/src/app/Icons.o $(BUILD)/src/core/Stickers.o $(BUILD)/src/app/StickerPlayer.o \
		$(BUILD)/src/app/TouchScroll.o $(BUILD)/src/core/Kinetic.o \
		$(BUILD)/src/app/WebmPlayer.o $(BUILD)/src/app/LottieRenderer.o \
		$(BUILD)/src/core/Lottie.o $(BUILD)/src/core/Webm.o
	$(CXX) -o $@ $^ -lbe -ltranslation -lz

# Scroll position through real resizes, in a visible window.
live-scroll: $(BUILD)/live_scroll
$(BUILD)/live_scroll: $(BUILD)/tests/live_scroll.o $(BUILD)/src/app/MessageView.o \
		$(BUILD)/src/app/BitmapUtils.o $(BUILD)/src/app/FileSaving.o $(BUILD)/src/core/Format.o
	$(CXX) -o $@ $^ -lbe -ltranslation

# Saving received files: copying, and the file type the copy gets.
file-saving-test: $(BUILD)/file_saving_test
	$(BUILD)/file_saving_test
$(BUILD)/file_saving_test: $(BUILD)/tests/file_saving_test.o $(BUILD)/src/app/FileSaving.o \
		$(BUILD)/src/app/ChatFiles.o
	$(CXX) -o $@ $^ -lbe

# Recording voice messages: the OGG/Opus file, read back by the Media Kit.
voice-record-test: $(BUILD)/voice_record_test
	$(BUILD)/voice_record_test
$(BUILD)/voice_record_test: $(BUILD)/tests/voice_record_test.o $(BUILD)/src/app/VoiceRecorder.o \
		$(BUILD)/src/core/VoiceNote.o
	$(CXX) -o $@ $^ -lbe -lmedia -lopus -logg

# Two seconds from the real sound input (needs one; not part of make test).
voice-record-live: $(BUILD)/voice_record_live
$(BUILD)/voice_record_live: $(BUILD)/tests/voice_record_live.o $(BUILD)/src/app/VoiceRecorder.o \
		$(BUILD)/src/core/VoiceNote.o
	$(CXX) -o $@ $^ -lbe -lmedia -lopus -logg

# What files to be sent are: photos, videos (size and length), documents.
media-probe-test: $(BUILD)/media_probe_test
	$(BUILD)/media_probe_test tests/data
$(BUILD)/media_probe_test: $(BUILD)/tests/media_probe_test.o $(BUILD)/src/app/MediaProbe.o \
		$(BUILD)/src/core/ChatHistory.o $(BUILD)/src/core/ChatList.o \
		$(BUILD)/src/core/Format.o
	$(CXX) -o $@ $^ -lbe -lmedia -ltranslation

# The media viewer's video playback: frames, clock, pause, seek, end, loop.
video-playback-test: $(BUILD)/video_playback_test
	$(BUILD)/video_playback_test tests/data
$(BUILD)/video_playback_test: $(BUILD)/tests/video_playback_test.o \
		$(BUILD)/src/app/VideoPlayback.o
	$(CXX) -o $@ $^ -lbe -lmedia

# The media viewer window with a file, to look at.
media-viewer-demo: $(BUILD)/media_viewer_demo
$(BUILD)/media_viewer_demo: $(BUILD)/tests/media_viewer_demo.o $(BUILD)/src/app/MediaWindow.o \
		$(BUILD)/src/app/VideoPlayback.o $(BUILD)/src/core/ChatHistory.o \
		$(BUILD)/src/core/ChatList.o $(BUILD)/src/core/Format.o
	$(CXX) -o $@ $^ -lbe -lmedia -ltranslation

# The Deskbar item with a made-up count (stands in for the app).
deskbar-demo: $(BUILD)/deskbar_demo $(BUILD)/PowergramDeskbar
$(BUILD)/deskbar_demo: $(BUILD)/tests/deskbar_demo.o
	$(CXX) -o $@ $^ -lbe

# Layout timing for the message view; not part of the app.
bench: $(BUILD)/bench_messageview
$(BUILD)/bench_messageview: $(BUILD)/tests/bench_messageview.o $(BUILD)/src/app/MessageView.o \
		$(BUILD)/src/app/BitmapUtils.o $(BUILD)/src/app/FileSaving.o $(BUILD)/src/core/Format.o
	$(CXX) -o $@ $^ -lbe -ltranslation

$(BUILD)/$(NAME).rsrc: src/app/Powergram.rdef
	@mkdir -p $(dir $@)
	rc -o $@ $<
else
all:
	@echo "The app builds on Haiku or Renku, on VitruvianOS (pkg-config vos), or on Linux"
	@echo "with Cosmoe (COSMOE_ROOT=$(COSMOE_ROOT));"
	@echo "'make test' runs the core tests anywhere."
	@false
endif

$(BUILD)/src/app/App.o: haiku-app.env
$(BUILD)/src/app/App.o: override CXXFLAGS += -DAPP_VERSION='"$(APP_VERSION)"'

$(BUILD)/%.o: %.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -MMD -MP -c -o $@ $<

$(BUILD)/test_core: $(CORE_OBJS) $(BUILD)/tests/test_core.o
	$(CXX) -o $@ $^ -lz

test: $(BUILD)/test_core version-check
	$(BUILD)/test_core

# The version is in haiku-app.env and the .rdef (app_version, long_info):
# Get Info would show one, the package and Telegram's device list the other.
version-check:
	@v="$$(sed -n 's/.*major *= *\([0-9]*\).*/\1/p' src/app/Powergram.rdef).$$(sed -n \
		's/.*middle *= *\([0-9]*\).*/\1/p' src/app/Powergram.rdef).$$(sed -n \
		's/.*minor *= *\([0-9]*\).*/\1/p' src/app/Powergram.rdef)"; \
	[ "$$v" = "$(APP_VERSION)" ] && grep -q "Powergram $(APP_VERSION)," src/app/Powergram.rdef \
		|| { echo "version: haiku-app.env says $(APP_VERSION), Powergram.rdef $$v (or its long_info)"; exit 1; }

# The login QR code read back by a real QR reader (needs zbarimg).
qr-check: $(BUILD)/qr_dump
	$(BUILD)/qr_dump "tg://login?token=AQKx2PmVZ3c4uVq1_mNbYpTj0mUeQxV9gsQjEz5oW8kRqA" > $(BUILD)/qr.pbm
	test "$$(zbarimg -q --raw $(BUILD)/qr.pbm)" = "tg://login?token=AQKx2PmVZ3c4uVq1_mNbYpTj0mUeQxV9gsQjEz5oW8kRqA"
	@echo "the QR code reads back"
$(BUILD)/qr_dump: $(BUILD)/tests/qr_dump.o $(BUILD)/src/core/QrCode.o \
		$(BUILD)/src/third_party/qrcodegen/qrcodegen.o
	$(CXX) -o $@ $^

clean:
	rm -rf $(BUILD) $(NAME)

-include $(CORE_OBJS:.o=.d) $(APP_OBJS:.o=.d) $(BUILD)/tests/test_core.d

.PHONY: version-check all test qr-check clean bench live-scroll pickers-demo mockup voice_play video-playback-test media-viewer-demo \
	formatting-test

voice_play: $(BUILD)/voice_play
$(BUILD)/voice_play: $(BUILD)/tests/voice_play.o $(BUILD)/src/app/VoicePlayer.o
	$(CXX) -o $@ $^ -lbe -lmedia
