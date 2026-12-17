// SPDX-License-Identifier: GPL-3.0-or-later
#include "Mp4.h"

#include <algorithm>

namespace pp {

namespace {

uint32_t
U32(const std::string& d, size_t at)
{
	return (uint32_t)(uint8_t)d[at] << 24 | (uint32_t)(uint8_t)d[at + 1] << 16
		| (uint32_t)(uint8_t)d[at + 2] << 8 | (uint8_t)d[at + 3];
}


uint64_t
U64(const std::string& d, size_t at)
{
	return (uint64_t)U32(d, at) << 32 | U32(d, at + 4);
}


// A box: its type and where its contents are.
struct Box {
	std::string type;
	size_t begin = 0;
	size_t end = 0;
};


// The boxes directly inside [begin, end).
std::vector<Box>
Children(const std::string& d, size_t begin, size_t end)
{
	std::vector<Box> boxes;
	size_t at = begin;
	while (at + 8 <= end) {
		uint64_t size = U32(d, at);
		size_t header = 8;
		if (size == 1) {
			if (at + 16 > end)
				break;
			size = U64(d, at + 8);
			header = 16;
		} else if (size == 0)
			size = end - at;
		if (size < header || size > end - at)
			break;
		boxes.push_back({d.substr(at + 4, 4), at + header, at + (size_t)size});
		at += (size_t)size;
	}
	return boxes;
}


const Box*
Find(const std::vector<Box>& boxes, const char* type)
{
	for (const Box& box : boxes)
		if (box.type == type)
			return &box;
	return nullptr;
}


// A full box's table: its entry count (after version and flags), or 0 if
// `entrySize`-byte entries wouldn't fit.
uint32_t
Entries(const std::string& d, const Box& box, size_t before, size_t entrySize)
{
	if (box.end - box.begin < 8 + before)
		return 0;
	uint32_t count = U32(d, box.begin + 4 + before);
	if ((box.end - box.begin - 8 - before) / entrySize < count)
		return 0;
	return count;
}


bool
ParseTrack(const std::string& d, const Box& trak, Mp4Video* video)
{
	const Box* mdia = Find(Children(d, trak.begin, trak.end), "mdia");
	if (mdia == nullptr)
		return false;
	std::vector<Box> media = Children(d, mdia->begin, mdia->end);
	const Box* hdlr = Find(media, "hdlr");
	const Box* mdhd = Find(media, "mdhd");
	const Box* minf = Find(media, "minf");
	if (hdlr == nullptr || hdlr->end - hdlr->begin < 12 || d.compare(hdlr->begin + 8, 4, "vide") != 0
		|| mdhd == nullptr || minf == nullptr)
		return false;
	bool v1 = d[mdhd->begin] == 1;
	if (mdhd->end - mdhd->begin < (v1 ? 32u : 20u))
		return false;
	uint32_t timescale = U32(d, mdhd->begin + (v1 ? 20 : 12));
	uint64_t duration = v1 ? U64(d, mdhd->begin + 24) : U32(d, mdhd->begin + 16);
	if (timescale == 0)
		return false;

	const Box* stbl = Find(Children(d, minf->begin, minf->end), "stbl");
	if (stbl == nullptr)
		return false;
	std::vector<Box> tables = Children(d, stbl->begin, stbl->end);
	const Box* stsd = Find(tables, "stsd");
	const Box* stts = Find(tables, "stts");
	const Box* stsz = Find(tables, "stsz");
	const Box* stsc = Find(tables, "stsc");
	const Box* stco = Find(tables, "stco");
	const Box* co64 = Find(tables, "co64");
	if (stsd == nullptr || stts == nullptr || stsz == nullptr || stsc == nullptr
		|| (stco == nullptr && co64 == nullptr))
		return false;

	// The sample description: a visual sample entry (86 bytes with its
	// header) and the decoder setup box inside it.
	std::vector<Box> entries = Children(d, stsd->begin + 8, stsd->end);
	if (entries.empty() || entries[0].end - entries[0].begin < 78)
		return false;
	const Box& entry = entries[0];
	if (entry.type == "avc1" || entry.type == "avc3")
		video->codec = "avc1";
	else if (entry.type == "hvc1" || entry.type == "hev1")
		video->codec = "hvc1";
	else
		return false;
	video->width = (uint8_t)d[entry.begin + 24] << 8 | (uint8_t)d[entry.begin + 25];
	video->height = (uint8_t)d[entry.begin + 26] << 8 | (uint8_t)d[entry.begin + 27];
	const Box* config = Find(Children(d, entry.begin + 78, entry.end),
		video->codec == "avc1" ? "avcC" : "hvcC");
	if (config == nullptr)
		return false;
	video->config = d.substr(config->begin, config->end - config->begin);

	// Sample sizes.
	if (stsz->end - stsz->begin < 12)
		return false;
	uint32_t fixedSize = U32(d, stsz->begin + 4);
	uint32_t count = U32(d, stsz->begin + 8);
	if (fixedSize == 0 && Entries(d, *stsz, 4, 4) < count)
		return false;
	if (count == 0 || count > 1000000)
		return false;
	video->samples.assign(count, Mp4Sample());
	for (uint32_t i = 0; i < count; i++)
		video->samples[i].size = fixedSize != 0 ? fixedSize : U32(d, stsz->begin + 12 + 4 * i);

	// Times, from each run of equal durations.
	uint32_t runs = Entries(d, *stts, 0, 8);
	uint64_t ticks = 0;
	uint32_t index = 0;
	for (uint32_t r = 0; r < runs && index < count; r++) {
		uint32_t n = U32(d, stts->begin + 8 + 8 * r);
		uint32_t delta = U32(d, stts->begin + 12 + 8 * r);
		for (uint32_t k = 0; k < n && index < count; k++, index++) {
			video->samples[index].time = (int64_t)(ticks * 1000 / timescale);
			ticks += delta;
		}
	}
	for (; index < count; index++)
		video->samples[index].time = (int64_t)(ticks * 1000 / timescale);
	video->duration = (int64_t)(std::max<uint64_t>(duration, ticks) * 1000 / timescale);

	// Where each sample is: chunks at the given offsets, filled in order,
	// with as many samples each as the sample-to-chunk runs say.
	bool wide = stco == nullptr;
	const Box& offsets = wide ? *co64 : *stco;
	uint32_t chunks = Entries(d, offsets, 0, wide ? 8 : 4);
	uint32_t stscRuns = Entries(d, *stsc, 0, 12);
	if (chunks == 0 || stscRuns == 0)
		return false;
	index = 0;
	uint32_t previous = 0;
	for (uint32_t r = 0; r < stscRuns && index < count; r++) {
		uint32_t first = U32(d, stsc->begin + 8 + 12 * r);
		uint32_t perChunk = U32(d, stsc->begin + 12 + 12 * r);
		uint32_t last = r + 1 < stscRuns ? U32(d, stsc->begin + 20 + 12 * r) - 1 : chunks;
		// Runs start further on each time and hold samples, as the format
		// says: runs that go back to chunk 1 again and again would walk
		// every chunk each time (hours for a crafted 64 MB GIF).
		if (first <= previous || perChunk == 0)
			return false;
		previous = first;
		for (uint32_t c = first; c <= last && c <= chunks && index < count; c++) {
			uint64_t at = wide ? U64(d, offsets.begin + 8 + 8 * (c - 1))
				: U32(d, offsets.begin + 8 + 4 * (c - 1));
			for (uint32_t k = 0; k < perChunk && index < count; k++, index++) {
				Mp4Sample& sample = video->samples[index];
				if (at > d.size() || sample.size > d.size() - at)
					return false;
				sample.offset = (size_t)at;
				at += sample.size;
			}
		}
	}
	return index == count;
}

} // namespace


bool
ParseMp4(const std::string& file, Mp4Video* video)
{
	*video = Mp4Video();
	std::vector<Box> top = Children(file, 0, file.size());
	const Box* moov = Find(top, "moov");
	if (top.empty() || top[0].type != "ftyp" || moov == nullptr)
		return false;
	for (const Box& box : Children(file, moov->begin, moov->end)) {
		if (box.type != "trak")
			continue;
		Mp4Video track;
		if (ParseTrack(file, box, &track)) {
			*video = track;
			return true;
		}
	}
	return false;
}

} // namespace pp
