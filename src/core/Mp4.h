// SPDX-License-Identifier: GPL-3.0-or-later
// GIFs: Telegram sends them as silent MP4 files (H.264, sometimes HEVC).
// This finds the video track's coded pictures and the decoder setup in
// one; decoding is left to FFmpeg (Mp4Player.cpp).
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace pp {

struct Mp4Sample {
	size_t offset = 0;         // where the coded picture is in the file
	uint32_t size = 0;
	int64_t time = 0;          // milliseconds from the start, decode order
};

struct Mp4Video {
	std::string codec;         // "avc1" (H.264) or "hvc1" (HEVC)
	std::string config;        // the avcC or hvcC box's contents
	int32_t width = 0;
	int32_t height = 0;
	int64_t duration = 0;      // milliseconds
	std::vector<Mp4Sample> samples;
};

// Reads an MP4 file's first video track (not fragmented MP4). False if it
// isn't MP4, has no H.264 or HEVC video, or its tables point outside it.
bool ParseMp4(const std::string& file, Mp4Video* video);

} // namespace pp
