/*
 * Copyright (C) 2024-2026 David C. Manuelda (StormBytePP)
 *
 * This file is part of StormByte-Multimedia.
 *
 * StormByte-Multimedia original source is dual-licensed:
 *
 * 1. GNU Lesser General Public License v3.0 (or later)
 *    You may redistribute and/or modify this file under the terms of the
 *    GNU Lesser General Public License as published by the Free Software
 *    Foundation, either version 3 of the License, or (at your option)
 *    any later version.
 *
 * 2. Commercial license
 *    Alternatively, this file may be used under the terms of a commercial
 *    license agreement with the copyright holder
 *    (David C. Manuelda <StormByte@gmail.com>).
 *
 * Both licenses apply only to original StormByte-Multimedia source in this
 * file. Third-party components — including FFmpeg and embedded trained data —
 * remain under their own licenses and are not covered by the commercial grant.
 *
 * A written StormByte commercial agreement may license this original source
 * on terms other than the LGPL, including specific use, distribution or
 * linking arrangements such as static linking, as stated in that agreement.
 * It does not grant rights to dependencies or waive their license conditions.
 * Enabling WITH_GPL or WITH_NONFREE may include components with separate
 * obligations for modification, linking (static or dynamic), redistribution
 * or works that incorporate them. The person modifying, linking, packaging or
 * distributing the resulting work is responsible for determining and meeting
 * all applicable requirements, including any needed patent permissions.
 * A StormByte commercial agreement does not provide those rights for GPL or
 * nonfree components.
 *
 * Neither license grants any patent rights. Any patent licenses required
 * to use this software or third-party components must be obtained separately
 * from the patent holders.
 *
 * StormByte-Multimedia is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public License
 * version 3 along with StormByte-Multimedia. If not, see
 * <https://www.gnu.org/licenses/lgpl-3.0.html>.
 *
 * SPDX-License-Identifier: LGPL-3.0-or-later OR LicenseRef-StormByte-Commercial
 */

#include <StormByte/multimedia/ffmpeg/AVCodecParameters.hxx>
#include <StormByte/multimedia/ffmpeg/convert.hxx>
#include <StormByte/multimedia/backend/pipeline/activity.hxx>
#include <StormByte/multimedia/backend/pipeline/ceiling.hxx>
#include <StormByte/multimedia/backend/pipeline/encoder.hxx>
#include <StormByte/multimedia/ffmpeg/video_input.hxx>
#include <StormByte/multimedia/backend/pipeline/packet.hxx>
#include <StormByte/multimedia/pipeline/encoder.hxx>
#include <StormByte/multimedia/pipeline/config/audio.hxx>
#include <StormByte/multimedia/pipeline/config/subtitle.hxx>
#include <StormByte/multimedia/pipeline/config/video.hxx>
#include <StormByte/multimedia/pipeline/item.hxx>
#include <StormByte/multimedia/pipeline/packet.hxx>
#include <StormByte/multimedia/pipeline/side_data.hxx>
#include <tables/encoder/table.hxx>

#include <charconv>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

extern "C" {
	#include <libavcodec/avcodec.h>
	#include <libavcodec/packet.h>
	#include <libavutil/avutil.h>
	#include <libavutil/channel_layout.h>
	#include <libavutil/mathematics.h>
	#include <libavutil/opt.h>
	#include <libavutil/rational.h>
}

using namespace StormByte::Multimedia;
using namespace StormByte::Multimedia::Backend::Pipeline;
namespace FFmpeg = StormByte::Multimedia::FFmpeg;
using StormByte::Multimedia::Pipeline::Producer;
using StormByte::Multimedia::Pipeline::SideData;
using StormByte::Multimedia::Pipeline::SideDataKind;

namespace {
	bool HardwareEncoder(std::string_view name, const Tables::Encoder::EncoderDef* row) noexcept {
		if (row && row->features.Has(Feature::HardwareAcceleration))
			return true;
		const auto ends = [&](std::string_view suffix) noexcept {
			return name.size() >= suffix.size() && name.substr(name.size() - suffix.size()) == suffix;
		};
		return ends("_nvenc") || ends("_qsv") || ends("_amf") || ends("_vaapi")
			|| ends("_videotoolbox") || ends("_mediacodec") || ends("_mf")
			|| ends("_d3d12va") || ends("_v4l2m2m") || ends("_vulkan");
	}

	// One item gets the whole CPU budget. Height does not shrink it: a 360p
	// picture cannot fill every core, and the batch fills the machine by
	// running several items. Hardware keeps one CPU thread. Audio and
	// subtitles take one. VP9 still cannot use more workers than rows.
	unsigned ScheduledThreads(const StormByte::Multimedia::Pipeline::Plan* plan,
		const Tables::Encoder::EncoderDef* row, bool video, unsigned height) noexcept {
		const std::string_view name = row ? std::string_view{row->name} : std::string_view{};
		if (!video || HardwareEncoder(name, row))
			return 1;
		unsigned share = plan ? Ceiling::CpuBudget(*plan) : Ceiling::MaxThreads();
		if (name == "libvpx-vp9")
			share = Encoder::Vp9Workers(height, share);
		return std::max(share, 1u);
	}

	std::optional<Property::Duration> TicksToPts(std::int64_t ticks, FFmpeg::AVRational timeBase) noexcept {
		if (ticks == AV_NOPTS_VALUE || !timeBase.Valid())
			return std::nullopt;
		const std::int64_t ns = timeBase.Rescale(ticks, FFmpeg::Nanosecond);
		// B-frame reordering yields negative DTS ahead of the first PTS; keep them.
		return Property::Duration{std::chrono::nanoseconds{ns}};
	}

	std::optional<Property::Duration> TicksToDuration(std::int64_t ticks, FFmpeg::AVRational timeBase) noexcept {
		if (ticks == AV_NOPTS_VALUE || ticks <= 0 || !timeBase.Valid())
			return std::nullopt;
		const std::int64_t ns = timeBase.Rescale(ticks, FFmpeg::Nanosecond);
		if (ns <= 0)
			return std::nullopt;
		return Property::Duration{std::chrono::nanoseconds{ns}};
	}

	std::vector<std::pair<std::string, std::string>> SplitBlob(std::string_view blob) {
		std::vector<std::pair<std::string, std::string>> out;
		std::string_view rest = blob;
		while (!rest.empty()) {
			const auto cut = rest.find(':');
			const auto piece = rest.substr(0, cut);
			const auto eq = piece.find('=');
			if (eq != std::string_view::npos && eq > 0)
				out.emplace_back(std::string(piece.substr(0, eq)), std::string(piece.substr(eq + 1)));
			if (cut == std::string_view::npos)
				break;
			rest = rest.substr(cut + 1);
		}

		return out;
	}

	std::string JoinBlob(const std::map<std::string, std::string>& values) {
		std::string out;
		for (const auto& [key, value] : values) {
			if (key.empty())
				continue;
			if (!out.empty())
				out += ':';
			out += key;
			out += '=';
			out += value;
		}

		return out;
	}

	bool HasKey(const char* key) noexcept {
		return key && key[0] != '\0';
	}

	bool IsResourceThreadKey(std::string_view key) {
		std::string normalized;
		normalized.reserve(key.size());
		for (const char c : key) {
			if (c == '-' || c == '_')
				continue;
			normalized.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
		}
		return normalized == "threads" || normalized == "threadcount"
			|| normalized == "logicalprocessors" || normalized == "lp"
			|| normalized == "pools" || normalized == "numapools"
			|| normalized == "framethreads" || normalized == "lookaheadthreads"
			|| normalized == "rowmt" || normalized == "wpp"
			|| normalized == "kvazaarparams";
	}

	// Locale-independent shortest round-trip text ("23", "18.5").
	std::string Number(double value) {
		char text[64];
		const auto result = std::to_chars(text, text + sizeof(text), value);
		return std::string(text, result.ptr);
	}

	const ::AVOption* FindOption(const ::AVCodec* codec, const char* key) noexcept {
		if (codec->priv_class) {
			const ::AVClass* priv = codec->priv_class;
			if (const auto* option = av_opt_find(&priv, key, nullptr, 0, AV_OPT_SEARCH_FAKE_OBJ))
				return option;
		}
		const ::AVClass* generic = avcodec_get_class();
		return av_opt_find(&generic, key, nullptr, 0, AV_OPT_SEARCH_FAKE_OBJ);
	}

	bool IntegerOption(const ::AVOption* option) noexcept {
		switch (option ? option->type : AV_OPT_TYPE_FLOAT) {
			case AV_OPT_TYPE_INT: case AV_OPT_TYPE_INT64: case AV_OPT_TYPE_UINT64:
			case AV_OPT_TYPE_UINT: case AV_OPT_TYPE_BOOL: case AV_OPT_TYPE_FLAGS:
				return true;
			default:
				return false;
		}
	}

	std::int64_t BufSizeBits(const StormByte::Multimedia::Pipeline::Encoder& encoder) noexcept {
		if (encoder.MaxBitRate())
			return *encoder.MaxBitRate() * 2;
		if (encoder.BitRate())
			return *encoder.BitRate() * 2;
		return 0;
	}
}

bool Encoder::PrepareForHeader(StormByte::Multimedia::Pipeline::Encoder&) {
	return true;
}

bool Encoder::PrepareForMux(StormByte::Multimedia::Pipeline::Encoder& owner) {
	return owner.m_backend && owner.m_backend->PrepareForHeader(owner);
}

bool Encoder::RestoreLook(const StormByte::Multimedia::Pipeline::Encoder& owner,
	StormByte::Multimedia::FFmpeg::AVFrame& frame) noexcept {
	return owner.m_backend && owner.m_backend->RestoreLook(frame);
}

std::int64_t Encoder::NsToTicks(std::int64_t ns, FFmpeg::AVRational timeBase) noexcept {
	if (ns < 0 || !timeBase.Valid())
		return FFmpeg::NoPts;
	return FFmpeg::Nanosecond.Rescale(ns, timeBase);
}

StormByte::Safe::Shared<StormByte::Multimedia::Pipeline::Packet> Encoder::MakePacket(
	StormByte::Multimedia::Pipeline::Encoder& owner,
	enum Type type, int index, const StormByte::Multimedia::FFmpeg::AVPacket& raw,
	AVRational timeBase, bool keepPacketHdrPlus) {
	StormByte::Safe::Binary bytes;
	const auto* data = raw.Data();
	const int size = raw.Size();
	if (data && size > 0) {
		const auto* rawBytes = reinterpret_cast<const std::byte*>(data);
		bytes.assign(std::span<const std::byte>{rawBytes, static_cast<std::size_t>(size)});
	}

	StormByte::Safe::Vector<SideData> attachments;
	for (int i = 0; i < raw.SideDataCount(); ++i) {
		int size = 0;
		const auto* data = raw.SideData(i, size);
		if (!data || size <= 0)
			continue;
		const int type = raw.SideDataType(i);
		if (type == AV_PKT_DATA_DYNAMIC_HDR10_PLUS && !keepPacketHdrPlus)
			continue;
		if (type != AV_PKT_DATA_DYNAMIC_HDR10_PLUS
			&& type != AV_PKT_DATA_MASTERING_DISPLAY_METADATA
			&& type != AV_PKT_DATA_CONTENT_LIGHT_LEVEL)
			continue;
		StormByte::Safe::Binary blob;
		blob.assign(std::span<const std::byte>{
			reinterpret_cast<const std::byte*>(data),
			static_cast<std::size_t>(size)
		});
		switch (type) {
			case AV_PKT_DATA_DYNAMIC_HDR10_PLUS:
				attachments.emplace_back(SideDataKind::HdrPlus,
					StormByte::Buffer::FIFO{std::move(blob)});
				break;
			case AV_PKT_DATA_MASTERING_DISPLAY_METADATA:
				attachments.emplace_back(SideDataKind::MasteringDisplay,
					StormByte::Buffer::FIFO{std::move(blob)});
				break;
			case AV_PKT_DATA_CONTENT_LIGHT_LEVEL:
				attachments.emplace_back(SideDataKind::ContentLight,
					StormByte::Buffer::FIFO{std::move(blob)});
				break;
			default:
				break;
		}
	}

	auto holder = StormByte::Safe::MakeUnique<Packet>();
	holder->Handle(raw.Ref());
	if (owner.m_backend) {
		if (const auto* ctx = owner.m_backend->Context(); ctx) {
			::AVCodecParameters* par = avcodec_parameters_alloc();
			if (par && avcodec_parameters_from_context(par, ctx) >= 0)
				holder->Parameters(StormByte::Multimedia::FFmpeg::AVCodecParameters(par));
			if (par)
				avcodec_parameters_free(&par);
		}
	}

	return owner.Wrap(
		type, index,
		StormByte::Buffer::FIFO{std::move(bytes)},
		TicksToPts(raw.Pts(), timeBase),
		TicksToPts(raw.Dts(), timeBase),
		TicksToDuration(raw.Duration(), timeBase),
		(raw.Flags() & AV_PKT_FLAG_KEY) != 0,
		std::move(attachments),
		std::move(holder));
}

StormByte::Safe::Optional<StormByte::Multimedia::Backend::Pipeline::Encoder::Opened>
StormByte::Multimedia::Backend::Pipeline::OpenCodec(
	StormByte::Multimedia::Pipeline::Encoder& owner,
	StormByte::Multimedia::FFmpeg::AVCodecParameters params,
	StormByte::Multimedia::FFmpeg::AVRational timeBase,
	Features need, const FFmpeg::AVFrame* firstFrame, FFmpeg::AVRational frameRate) {
	if (!owner.Destination().HasAccess(Operation::Write)) {
		owner.Fail("codec is not writable");
		return std::nullopt;
	}

	const std::string stormName{owner.Destination().Name()};
	const auto implementation = owner.Implementation();
	const std::string_view pin = implementation
		? std::string_view{*implementation} : std::string_view{};

	if (!pin.empty()) {
		if (avcodec_find_encoder_by_name(std::string(pin).c_str()) == nullptr) {
			owner.Fail("encoder implementation is unavailable");
			return std::nullopt;
		}

		const auto* listed = Tables::Encoder::FindRow(stormName, pin);
		if (!listed || !listed->features.Has(need)) {
			const Features depth = need & (Features{Feature::TenBit} | Feature::TwelveBit);
			owner.Fail(need.Has(Feature::DOVI) ? "encoder implementation lacks required Dolby Vision support"
				: listed && !listed->features.Has(depth) ? "encoder implementation does not support the input bit depth"
				: "encoder implementation lacks required features");
			return std::nullopt;
		}
	}

	const auto* row = Tables::Encoder::PickEncoder(stormName, pin, need);
	const ::AVCodec* codec = nullptr;
	if (row)
		codec = avcodec_find_encoder_by_name(row->name);
	if (!codec) {
		owner.Fail(need.Has(Feature::DOVI) ? "no native Dolby Vision encoder for destination codec"
			: need.HasAny(Features{Feature::TenBit} | Feature::TwelveBit) ? "no encoder for destination codec supports the input bit depth"
			: "no encoder for destination codec");
		return std::nullopt;
	}
	if (codec->id == AV_CODEC_ID_MPEG4 && timeBase.Valid() && timeBase.den > 65535) {
		int denominator = 0;
		for (int candidate = 65535; candidate > 0; --candidate) {
			if (timeBase.den % candidate == 0
				&& (!frameRate.Valid() || candidate % frameRate.num == 0)) {
				denominator = candidate;
				break;
			}
		}
		if (!denominator && frameRate.Valid() && frameRate.num <= 65535)
			denominator = (65535 / frameRate.num) * frameRate.num;
		if (!denominator)
			denominator = 65535;
		timeBase = FFmpeg::AVRational{1, denominator};
	}
	const auto plan = owner.Plan();
	const bool video = owner.Destination().Type() == StormByte::Multimedia::Type::Video;
	const unsigned threadCount = ScheduledThreads(plan.get(), row, video,
		static_cast<unsigned>(std::max(params.Height(), 0)));

	if (owner.CRF() && (!row || !HasKey(row->crf_key))) {
		owner.Fail("encoder implementation does not support CRF");
		return std::nullopt;
	}

	if (owner.BitRate() && (!row || !HasKey(row->bitrate_key))) {
		owner.Fail("encoder implementation does not support BitRate");
		return std::nullopt;
	}

	if (owner.MaxBitRate() && (!row || !HasKey(row->maxrate_key))) {
		owner.Fail("encoder implementation does not support MaxBitRate");
		return std::nullopt;
	}

	if (owner.Preset() && (!row || !HasKey(row->preset_key))) {
		owner.Fail("encoder implementation does not support Preset");
		return std::nullopt;
	}

	if (owner.Tune() && (!row || !HasKey(row->style_key))) {
		owner.Fail("encoder implementation does not support Tune");
		return std::nullopt;
	}

	const auto fineSnapshot = owner.FineTune();
	std::map<std::string, std::string> fine;
	for (const auto& [key, value] : fineSnapshot)
		fine.emplace(std::string{key}, std::string{value});
	// Full keeps an explicit pool, but a FineTune thread key is an intentional
	// override (SVT lp, VP9 threads). Medium, Low and a host ThreadBudget do not.
	const bool lockThreadFineTune = plan && (plan->ThreadBudget() != 0
		|| plan->Resources() != StormByte::Multimedia::Pipeline::ResourceUsage::Full);
	if (lockThreadFineTune && threadCount > 0) {
		for (const auto& [key, value] : fine) {
			(void)value;
			if (IsResourceThreadKey(key)) {
				owner.Fail("FineTune cannot override the Transcoder resource thread policy");
				return std::nullopt;
			}
		}
	}
	for (const auto& [key, value] : fine) {
		(void)value;
		if (key == "bufsize" || key == "vbv-bufsize") {
			owner.Fail("FineTune cannot set bufsize");
			return std::nullopt;
		}
	}

	std::map<std::string, std::string> blob;
	std::map<std::string, std::string> opts;
	if (row && need.Has(Feature::HDR10))
		for (auto& pair : SplitBlob(row->signal_hdr10 ? row->signal_hdr10 : ""))
			blob.insert(std::move(pair));

	if (owner.CRF() && row && HasKey(row->crf_key)) {
		const double quality = *owner.CRF();
		if (!std::isfinite(quality)) {
			owner.Fail("CRF must be a finite number");
			return std::nullopt;
		}
		if (codec->type == AVMEDIA_TYPE_AUDIO) {
			// Audio quality uses the encoder's native scale through qscale (libvorbis -q, libmp3lame -V).
			opts.emplace("flags", "+qscale");
			opts.emplace(row->crf_key, std::to_string(std::lround(quality * FF_QP2LAMBDA)));
		}
		else {
			if (IntegerOption(FindOption(codec, row->crf_key)) && quality != std::floor(quality)) {
				owner.Fail(std::string("encoder implementation needs an integer CRF for '") + row->crf_key + "'");
				return std::nullopt;
			}
			opts.emplace(row->crf_key, Number(quality));
		}
	}
	if (owner.BitRate() && row && HasKey(row->bitrate_key))
		opts.emplace(row->bitrate_key, std::to_string(*owner.BitRate()));
	else if (owner.CRF() && !owner.BitRate() && row && HasKey(row->bitrate_key)
		&& (std::string_view(row->name) == "libvpx" || std::string_view(row->name) == "libvpx-vp9"))
		opts.emplace(row->bitrate_key, "0");
	if (owner.MaxBitRate() && row && HasKey(row->maxrate_key))
		opts.emplace(row->maxrate_key, std::to_string(*owner.MaxBitRate()));
	// MPEG-4 Part 2 encoders reject a VBV buffer without a peak rate, so pair them.
	const bool pairedVbv = row && (std::string_view(row->name) == "mpeg4" || std::string_view(row->name) == "libxvid");
	if (row && HasKey(row->bufsize_key) && (pairedVbv ? static_cast<bool>(owner.MaxBitRate()) : (owner.BitRate() || owner.MaxBitRate())))
		opts.emplace(row->bufsize_key, std::to_string(BufSizeBits(owner)));
	if (need.Has(Feature::DOVI) && row && std::string_view(row->name) == "libx265") {
		if ((owner.MaxBitRate() && *owner.MaxBitRate() <= 0) || (owner.BitRate() && *owner.BitRate() <= 0)) {
			owner.Fail("Dolby Vision requires positive VBV bitrate settings");
			return std::nullopt;
		}
		const auto maxRate = owner.MaxBitRate().value_or(owner.BitRate().value_or(20000000));
		opts.try_emplace(row->maxrate_key, std::to_string(maxRate));
		opts.try_emplace(row->bufsize_key, std::to_string(maxRate));
	}
	if (owner.Preset() && row && HasKey(row->preset_key))
		opts.emplace(row->preset_key, std::string{*owner.Preset()});
	if (owner.Tune() && row && HasKey(row->style_key))
		opts.emplace(row->style_key, std::string{*owner.Tune()});

	const std::string_view implementationName = row ? std::string_view{row->name} : std::string_view{};
	const bool explicitThreadCount = implementationName == "libx264" || implementationName == "libx265"
		|| implementationName == "libopenh264" || implementationName == "libaom-av1"
		|| implementationName == "libvpx" || implementationName == "libvpx-vp9";
	// libx265 copies this into frameNumThreads. One frame's wavefront cannot
	// fill a 32-core pool, and more than 15 frame encoders is the point at
	// which a 4K picture stops scaling. The pool below still gets the budget.
	const unsigned frameThreads = implementationName == "libx265"
		? std::min(threadCount, 15u) : threadCount;
	const int openThreads = static_cast<int>(frameThreads);
	if (threadCount == 0 && explicitThreadCount && !fine.contains("threads")) {
		unsigned workers = Ceiling::MaxThreads();
		if (implementationName == "libx265" && workers >= 16)
			workers = 15;
		if (implementationName == "libvpx-vp9")
			workers = Encoder::Vp9Workers(static_cast<unsigned>(std::max(params.Height(), 0)), workers);
		opts.emplace("threads", std::to_string(workers));
	}
	else if (openThreads > 0 && FindOption(codec, "threads") && !fine.contains("threads"))
		opts.insert_or_assign("threads", std::to_string(openThreads));

	const bool pack = row && HasKey(row->tune_key);
	if (implementationName == "libx265") {
		if (!blob.contains("wpp") && !fine.contains("wpp"))
			blob.emplace("wpp", "1");
		if (threadCount > 0 && row && HasKey(row->tune_key)) {
			if (FindOption(codec, row->tune_key)) {
				if (!fine.contains("pools"))
					blob.insert_or_assign("pools", std::to_string(threadCount));
				// Do not set frame-threads. FFmpeg already copied the capped
				// count above into frameNumThreads, and an x265-param would
				// replace it. The pool is the budget; the frames fill it.
				// Lookahead is the serial front of that pool. Leave it on one
				// thread and the frame encoders sit idle on a 4K picture.
				// Lookahead shares the pool. A 32-wide pool can spare 8 threads.
				// A 4-thread share (one of eight small batch items) cannot:
				// those threads have to encode.
				unsigned lookahead = 1;
				if (threadCount >= 8)
					lookahead = std::min(frameThreads, std::max(threadCount / 4, 1u));
				if (!fine.contains("lookahead-threads"))
					blob.insert_or_assign("lookahead-threads",
						std::to_string(std::min(lookahead, 8u)));
				// A 360p wavefront has a handful of rows, so the batch fills
				// the machine by running several items. A 1080p or 4K frame
				// does not: B-frame dependencies leave the pool idle. pme and
				// pmode put that idle pool to work inside the frame. They stay
				// off below 1080p so the small-item case is unchanged.
				const int height = params.Height();
				if (height >= 1080 && threadCount >= 8
					&& !fine.contains("pme") && !fine.contains("pmode")) {
					blob.insert_or_assign("pme", "1");
					blob.insert_or_assign("pmode", "1");
				}
			}
		}
		else if (!blob.contains("pools") && !blob.contains("numa-pools")
			&& !fine.contains("pools") && !fine.contains("numa-pools")) {
			unsigned workers = Ceiling::MaxThreads();
			blob.emplace("pools", std::to_string(workers));
		}
	}

	if (threadCount > 0 && implementationName == "libsvtav1"
		&& row && HasKey(row->tune_key) && FindOption(codec, row->tune_key)
		&& !fine.contains("lp")) {
		// SVT-AV1's "lp" is a level (0-6), not a logical-processor count.
		// Map the budget to the level SVT would select for that many processors.
		// A Full FineTune lp replaces it; Medium and Low reject that override.
		blob.insert_or_assign("lp", std::to_string(Ceiling::SvtParallelismLevel(threadCount)));
	}

	if (threadCount > 0 && implementationName == "libkvazaar"
		&& FindOption(codec, "kvazaar-params") && !fine.contains("kvazaar-params")) {
		opts.insert_or_assign("kvazaar-params",
			"threads=" + std::to_string(threadCount));
	}

	if (implementationName == "libaom-av1" || implementationName == "libvpx-vp9") {
		if (threadCount > 0) {
			if (FindOption(codec, "row-mt") && !fine.contains("row-mt"))
				opts.insert_or_assign("row-mt", threadCount > 1 ? "1" : "0");
		}
		else if (!opts.contains("row-mt") && !fine.contains("row-mt"))
			opts.emplace("row-mt", "1");
	}

	for (const auto& [key, value] : fine) {
		if (key.empty())
			continue;
		if (need.Has(Feature::DOVI) && (key == "dolbyvision" || key == "dolby-vision-profile" || key == "dolby-vision-rpu"
			|| key == "vbv-maxrate" || key == "x265-params" || key == "svtav1-params")) {
			owner.Fail("FineTune cannot override native Dolby Vision preservation");
			return std::nullopt;
		}
		if (pack && key == row->tune_key) {
			owner.Fail("FineTune takes individual '" + std::string(row->tune_key) + "' keys, not the packed option itself");
			return std::nullopt;
		}
		if (blob.contains(key) && blob[key] != value) {
			owner.Fail("FineTune conflicts with HDR signaling key '" + key + "'");
			return std::nullopt;
		}

		if (opts.contains(key) && opts[key] != value) {
			owner.Fail("FineTune conflicts with encoder setter key '" + key + "'");
			return std::nullopt;
		}

		if (pack)
			blob.emplace(key, value);
		else
			opts.emplace(key, value);
	}

	if (pack) {
		const auto packed = JoinBlob(blob);
		if (!packed.empty())
			opts.emplace(row->tune_key, packed);
	}

	else {
		for (const auto& [key, value] : blob)
			opts.emplace(key, value);
	}

	if (codec) {
		params.CodecId(static_cast<int>(codec->id));
		params.CodecType(static_cast<int>(codec->type));
		if (codec->type == AVMEDIA_TYPE_AUDIO) {
			if (codec->id == AV_CODEC_ID_MP3 && params.Channels() > 2) {
				owner.Fail("MP3 encoder has unsupported channel layout; use an explicit downmix filter");
				return std::nullopt;
			}
			if (params.Format() == AV_SAMPLE_FMT_NONE) {
				const void* configs = nullptr;
				int count = 0;
				if (avcodec_get_supported_config(nullptr, codec, AV_CODEC_CONFIG_SAMPLE_FORMAT,
						0, &configs, &count) >= 0 && configs && count > 0) {
					const auto* fmts = static_cast<const AVSampleFormat*>(configs);
					params.Format(static_cast<int>(fmts[0]));
				}
			}

			if (params) {
				const void* layouts = nullptr;
				int count = 0;
				if (avcodec_get_supported_config(nullptr, codec, AV_CODEC_CONFIG_CHANNEL_LAYOUT,
						0, &layouts, &count) >= 0 && layouts && count > 0) {
					const auto* list = static_cast<const ::AVChannelLayout*>(layouts);
					const auto have = params.ChannelLayout();
					bool supported = false;
					if (have) {
						const auto* haveRaw = FFmpeg::ToRaw(have);
						for (int i = 0; i < count; ++i) {
							if (haveRaw && av_channel_layout_compare(haveRaw, &list[i]) == 0) {
								supported = true;
								break;
							}
						}
					}

					if (!supported) {
						// Automatic 7.1 to 5.1 conversion is allowed for AC-3/E-AC3 without a manual downmix filter.
						const ::AVChannelLayout* best = &list[0];
						const int n = have.NbChannels();
						for (int i = 0; i < count; ++i) {
							if (list[i].nb_channels <= n
								&& list[i].nb_channels >= best->nb_channels)
								best = &list[i];
						}

						params.CopyChannelLayout(FFmpeg::FromRaw(*best));
					}
				}
				else if (codec->id == AV_CODEC_ID_OPUS) {
					// libopus accepts only the Vorbis channel order (mapping family 1) without publishing it.
					static constexpr const char* vorbis[] = {
						"mono", "stereo", "3.0", "quad", "5.0", "5.1", "6.1", "7.1"};
					const int n = params.Channels();
					if (n >= 1 && n <= 8) {
						::AVChannelLayout wanted{};
						if (av_channel_layout_from_string(&wanted, vorbis[n - 1]) == 0) {
							const auto have = params.ChannelLayout();
							const auto* haveRaw = have ? FFmpeg::ToRaw(have) : nullptr;
							if (!haveRaw || av_channel_layout_compare(haveRaw, &wanted) != 0)
								params.CopyChannelLayout(FFmpeg::FromRaw(wanted));
							av_channel_layout_uninit(&wanted);
						}
					}
				}
			}
		}
	}

	StormByte::Safe::Map<StormByte::Safe::String, StormByte::Safe::String> options;
	for (const auto& [key, value] : opts)
		options.emplace(StormByte::Safe::String{key}, StormByte::Safe::String{value});
	NoteProcessingWeight(std::max(threadCount, 1u));
	auto opened = StormByte::Multimedia::FFmpeg::AVEncoder::Open(
		row->name, params, owner.Index(), options, timeBase, firstFrame,
		static_cast<int>(openThreads), frameRate);
	if (!opened.has_value()) {
		if (opened.error())
			owner.Fail(opened.error()->what());
		else
			owner.Fail(StormByte::Safe::String::ReplaceToken(
				"encoder '{}' on track {} failed to open without returning an error detail",
				row->name, owner.Index()));
		return std::nullopt;
	}

	Encoder::Opened out{std::move(opened.value()), timeBase, {}, {}};
	auto tb = out.Handle().TimeBase();
	if (tb.num <= 0 || tb.den <= 0)
		tb = timeBase;
	out.TimeBase(tb);
	if (row) {
		out.Implementation(row->name);
		out.Capabilities(row->features);
	}

	return out;
}

StormByte::Multimedia::FFmpeg::AVFrame* Encoder::FrameHandle(
	StormByte::Multimedia::Pipeline::Encoder& owner,
	StormByte::Multimedia::Pipeline::Frame& frame) noexcept {
	return static_cast<StormByte::Multimedia::FFmpeg::AVFrame*>(owner.FrameHandle(frame));
}

const StormByte::Multimedia::FFmpeg::AVFrame* Encoder::FrameHandle(
	StormByte::Multimedia::Pipeline::Encoder& owner,
	const StormByte::Multimedia::Pipeline::Frame& frame) noexcept {
	return static_cast<const StormByte::Multimedia::FFmpeg::AVFrame*>(owner.FrameHandle(frame));
}

void Encoder::CommitOpen(StormByte::Multimedia::Pipeline::Encoder& owner,
	const Opened& opened) {
	const auto& handle = opened.Handle();
	if (const auto* context = handle.Context(); context && context->codec_type == AVMEDIA_TYPE_VIDEO
		&& (context->width != handle.InputWidth() || context->height != handle.InputHeight())) {
		owner.Log(StormByte::Logger::Level::Notice, StormByte::Safe::String::ReplaceToken(
			"encoder '{}' adds centered, chroma-aligned black padding {}x{} -> {}x{} without scaling",
			opened.Implementation(), handle.InputWidth(), handle.InputHeight(), context->width, context->height));
	}
	if (!opened.Implementation().empty())
		owner.Implementation(StormByte::Safe::String{opened.Implementation()});
	owner.m_capabilities = opened.Capabilities();
}
