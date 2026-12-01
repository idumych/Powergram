// SPDX-License-Identifier: GPL-3.0-or-later
// GIFs in the chat: Telegram's silent MP4s (pp::ParseMp4), decoded with
// FFmpeg's libavcodec into a bitmap at the video's size (the chat view
// scales it), the frame due now each time it's asked, starting over at the
// end.
//
// libavcodec is loaded when the first GIF plays, whichever version is
// installed (Haiku's media add-on brings one, Renku arm64 has ffmpeg6 and
// ffmpeg8, Linux and V\OS desktops have their own), so the packages need
// none in particular and the build needs no FFmpeg headers: the few
// functions and the leading struct fields used here have kept their shape
// from FFmpeg 4 to 8. Without it, GIFs keep their still thumbnail.
#include "StickerPlayer.h"

#include <Bitmap.h>
#include <File.h>

#include <dlfcn.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <type_traits>
#include <string>
#include <vector>

#include "../core/Mp4.h"

namespace {

// The start of FFmpeg's structs, as far as it's used (unchanged since 4.0).
struct AvCodecParameters {
	int codecType;           // enum AVMediaType
	int codecId;             // enum AVCodecID
	uint32_t codecTag;
	uint8_t* extradata;
	int extradataSize;
};

struct AvFrame {
	uint8_t* data[8];
	int linesize[8];
	uint8_t** extendedData;
	int width;
	int height;
	int nbSamples;
	int format;              // enum AVPixelFormat
};

struct AvPacket {
	void* buf;
	int64_t pts;
	int64_t dts;
	uint8_t* data;
	int size;
};

const int kMediaTypeVideo = 0;
const int kCodecH264 = 27;
const int kCodecHevc = 173;
const int kPixYuv420p = 0;
const int kPixYuvj420p = 12;   // the same, full range
const int kPaddingSize = 64;   // AV_INPUT_BUFFER_PADDING_SIZE
const int kLogQuiet = -8;


// The FFmpeg functions used, from whichever libavcodec is installed.
struct Av {
	const void* (*findDecoder)(int) = nullptr;
	void* (*allocContext)(const void*) = nullptr;
	void (*freeContext)(void**) = nullptr;
	AvCodecParameters* (*allocParameters)() = nullptr;
	void (*freeParameters)(AvCodecParameters**) = nullptr;
	int (*parametersToContext)(void*, const AvCodecParameters*) = nullptr;
	int (*open)(void*, const void*, void**) = nullptr;
	int (*sendPacket)(void*, const AvPacket*) = nullptr;
	int (*receiveFrame)(void*, AvFrame*) = nullptr;
	void (*flush)(void*) = nullptr;
	AvPacket* (*allocPacket)() = nullptr;
	void (*freePacket)(AvPacket**) = nullptr;
	// libavutil
	AvFrame* (*allocFrame)() = nullptr;
	void (*freeFrame)(AvFrame**) = nullptr;
	void* (*mallocz)(size_t) = nullptr;
	int (*dictSet)(void**, const char*, const char*, int) = nullptr;
	void (*dictFree)(void**) = nullptr;
	void (*logSetLevel)(int) = nullptr;
};


// libavcodec and the libavutil it goes with (two major versions behind),
// loaded once; nullptr if there are none.
const Av*
LoadAv()
{
	static Av av;
	static bool tried = false;
	static bool loaded = false;
	if (tried)
		return loaded ? &av : nullptr;
	tried = true;
	for (int major = 63; major >= 58; major--) {
		char name[32];
		snprintf(name, sizeof(name), "libavcodec.so.%d", major);
		void* codec = dlopen(name, RTLD_NOW | RTLD_LOCAL);
		if (codec == nullptr)
			continue;
		snprintf(name, sizeof(name), "libavutil.so.%d", major - 2);
		void* util = dlopen(name, RTLD_NOW | RTLD_LOCAL);
		if (util == nullptr) {
			dlclose(codec);
			continue;
		}
		auto get = [](void* library, auto& function, const char* symbol) {
			function = (std::remove_reference_t<decltype(function)>)dlsym(library, symbol);
			return function != nullptr;
		};
		bool all = get(codec, av.findDecoder, "avcodec_find_decoder")
			&& get(codec, av.allocContext, "avcodec_alloc_context3")
			&& get(codec, av.freeContext, "avcodec_free_context")
			&& get(codec, av.allocParameters, "avcodec_parameters_alloc")
			&& get(codec, av.freeParameters, "avcodec_parameters_free")
			&& get(codec, av.parametersToContext, "avcodec_parameters_to_context")
			&& get(codec, av.open, "avcodec_open2")
			&& get(codec, av.sendPacket, "avcodec_send_packet")
			&& get(codec, av.receiveFrame, "avcodec_receive_frame")
			&& get(codec, av.flush, "avcodec_flush_buffers")
			&& get(codec, av.allocPacket, "av_packet_alloc")
			&& get(codec, av.freePacket, "av_packet_free")
			&& get(util, av.allocFrame, "av_frame_alloc")
			&& get(util, av.freeFrame, "av_frame_free")
			&& get(util, av.mallocz, "av_mallocz")
			&& get(util, av.dictSet, "av_dict_set")
			&& get(util, av.dictFree, "av_dict_free");
		if (all) {
			// Damaged pictures would fill the terminal with complaints.
			if (get(util, av.logSetLevel, "av_log_set_level"))
				av.logSetLevel(kLogQuiet);
			loaded = true;
			return &av;
		}
		dlclose(util);
		dlclose(codec);
		av = Av();
	}
	return nullptr;
}


class Mp4Player : public StickerPlayer {
public:
	~Mp4Player() override
	{
		if (fFrame != nullptr)
			fAv->freeFrame(&fFrame);
		if (fPacket != nullptr)
			fAv->freePacket(&fPacket);
		if (fContext != nullptr)
			fAv->freeContext(&fContext);
		delete fBitmap;
	}

	bool Load(const BString& path)
	{
		fAv = LoadAv();
		if (fAv == nullptr)
			return false;
		BFile file(path.String(), B_READ_ONLY);
		off_t size = 0;
		// Telegram's GIFs are a few megabytes at most.
		if (file.InitCheck() != B_OK || file.GetSize(&size) != B_OK || size <= 0
			|| size > 64 * 1024 * 1024)
			return false;
		fData.assign(size, '\0');
		if (file.Read(&fData[0], size) != size || !pp::ParseMp4(fData, &fVideo))
			return false;
		if (fVideo.width <= 0 || fVideo.height <= 0 || fVideo.width > 2048
			|| fVideo.height > 2048)
			return false;

		int id = fVideo.codec == "avc1" ? kCodecH264 : kCodecHevc;
		const void* codec = fAv->findDecoder(id);
		if (codec == nullptr || (fContext = fAv->allocContext(codec)) == nullptr)
			return false;
		AvCodecParameters* parameters = fAv->allocParameters();
		if (parameters == nullptr)
			return false;
		parameters->codecType = kMediaTypeVideo;
		parameters->codecId = id;
		parameters->extradata = (uint8_t*)fAv->mallocz(fVideo.config.size() + kPaddingSize);
		if (parameters->extradata != nullptr) {
			memcpy(parameters->extradata, fVideo.config.data(), fVideo.config.size());
			parameters->extradataSize = (int)fVideo.config.size();
		}
		int status = fAv->parametersToContext(fContext, parameters);
		fAv->freeParameters(&parameters);
		if (status < 0)
			return false;
		// One thread: frames come out as soon as they're in, and a chat
		// full of GIFs doesn't start a thread per core for each.
		void* options = nullptr;
		fAv->dictSet(&options, "threads", "1", 0);
		status = fAv->open(fContext, codec, &options);
		fAv->dictFree(&options);
		if (status < 0 || (fPacket = fAv->allocPacket()) == nullptr
			|| (fFrame = fAv->allocFrame()) == nullptr)
			return false;

		const pp::Mp4Sample& last = fVideo.samples.back();
		fInterval = fVideo.samples.size() > 1
			? std::max<int64>(last.time / (int64)(fVideo.samples.size() - 1), 1) : 33;
		fLength = std::max<int64>(fVideo.duration, last.time + fInterval);
		fBitmap = new BBitmap(BRect(0, 0, fVideo.width - 1, fVideo.height - 1), B_RGBA32);
		fStart = system_time();
		return fBitmap->IsValid();
	}

	const BBitmap* Frame(int32, int32, bigtime_t now) override
	{
		int64 time = ((now - fStart) / 1000) % fLength;
		int32 target = 0;
		while (target + 1 < (int32)fVideo.samples.size()
			&& fVideo.samples[target + 1].time <= time)
			target++;
		if (fShown == target)
			return fBitmap;
		// Back to the start once it loops: the first picture is a keyframe.
		if (fShown < 0 || target < fShown)
			_Restart();
		// Pictures come out in the order they're shown, maybe a few behind
		// the ones put in; the last one is the decoder's to hand back.
		while (fShown < target) {
			if (fAv->receiveFrame(fContext, fFrame) == 0) {
				fShown++;
				if (fShown >= target)
					_Convert();
				continue;
			}
			if (fNext < fVideo.samples.size()) {
				_Send(fVideo.samples[fNext++]);
			} else if (!fDraining) {
				fAv->sendPacket(fContext, nullptr);
				fDraining = true;
			} else {
				fShown = target;   // fewer pictures than samples
				break;
			}
		}
		return fConverted ? fBitmap : nullptr;
	}

	bigtime_t FrameInterval() const override { return fInterval * 1000; }

private:
	void _Restart()
	{
		fAv->flush(fContext);
		fNext = 0;
		fShown = -1;
		fDraining = false;
	}

	void _Send(const pp::Mp4Sample& sample)
	{
		// FFmpeg reads a little past the end: the picture goes with padding.
		fPadded.assign(sample.size + kPaddingSize, 0);
		memcpy(fPadded.data(), fData.data() + sample.offset, sample.size);
		fPacket->data = fPadded.data();
		fPacket->size = (int)sample.size;
		fAv->sendPacket(fContext, fPacket);
	}

	// 4:2:0 (BT.601) into the bitmap, studio range or, for yuvj420p, full.
	void _Convert()
	{
		if (fFrame->format != kPixYuv420p && fFrame->format != kPixYuvj420p)
			return;
		bool full = fFrame->format == kPixYuvj420p;
		int32 width = std::min<int32>(fFrame->width, fVideo.width);
		int32 height = std::min<int32>(fFrame->height, fVideo.height);
		uint8* bits = (uint8*)fBitmap->Bits();
		int32 rowBytes = fBitmap->BytesPerRow();
		for (int32 y = 0; y < height; y++) {
			const uint8_t* yRow = fFrame->data[0] + y * fFrame->linesize[0];
			const uint8_t* uRow = fFrame->data[1] + (y >> 1) * fFrame->linesize[1];
			const uint8_t* vRow = fFrame->data[2] + (y >> 1) * fFrame->linesize[2];
			uint8* out = bits + y * rowBytes;
			for (int32 x = 0; x < width; x++, out += 4) {
				int c = full ? yRow[x] * 256 : (yRow[x] - 16) * 298;
				int d = uRow[x >> 1] - 128;
				int e = vRow[x >> 1] - 128;
				int r = full ? 359 * e : 409 * e;
				int g = full ? -88 * d - 183 * e : -100 * d - 208 * e;
				int b = full ? 454 * d : 516 * d;
				out[2] = (uint8)std::clamp((c + r + 128) >> 8, 0, 255);
				out[1] = (uint8)std::clamp((c + g + 128) >> 8, 0, 255);
				out[0] = (uint8)std::clamp((c + b + 128) >> 8, 0, 255);
				out[3] = 255;
			}
		}
		fConverted = true;
	}

	const Av* fAv = nullptr;
	std::string fData;
	pp::Mp4Video fVideo;
	void* fContext = nullptr;
	AvPacket* fPacket = nullptr;
	AvFrame* fFrame = nullptr;
	std::vector<uint8_t> fPadded;
	BBitmap* fBitmap = nullptr;
	size_t fNext = 0;            // the next sample to send
	int32 fShown = -1;           // pictures out of the decoder so far, - 1
	bool fDraining = false;
	bool fConverted = false;
	int64 fInterval = 33;        // milliseconds
	int64 fLength = 1;
	bigtime_t fStart = 0;
};

} // namespace


StickerPlayer*
OpenGifPlayer(const BString& path)
{
	if (path.IsEmpty())
		return nullptr;
	Mp4Player* player = new Mp4Player;
	if (!player->Load(path)) {
		delete player;
		return nullptr;
	}
	return player;
}
