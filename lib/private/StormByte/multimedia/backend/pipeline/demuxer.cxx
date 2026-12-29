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
#include <StormByte/multimedia/ffmpeg/AVDecoder.hxx>
#include <StormByte/multimedia/ffmpeg/AVFormatContext.hxx>
#include <StormByte/multimedia/ffmpeg/AVPacket.hxx>
#include <StormByte/multimedia/ffmpeg/AVStream.hxx>
#include <StormByte/multimedia/ffmpeg/property.hxx>
#include <StormByte/multimedia/backend/file_avio.hxx>
#include <StormByte/multimedia/backend/pipeline/ceiling.hxx>
#include <StormByte/multimedia/backend/pipeline/detail/decoder/audio.hxx>
#include <StormByte/multimedia/backend/pipeline/detail/decoder/subtitle.hxx>
#include <StormByte/multimedia/backend/pipeline/detail/decoder/video.hxx>
#include <StormByte/multimedia/backend/pipeline/demuxer.hxx>
#include <StormByte/multimedia/backend/pipeline/packet.hxx>
#include <StormByte/multimedia/pipeline/decoder.hxx>
#include <StormByte/multimedia/pipeline/demuxer.hxx>
#include <StormByte/multimedia/pipeline/packet.hxx>
#include <StormByte/multimedia/pipeline/plan.hxx>
#include <StormByte/multimedia/pipeline/track.hxx>
#include <StormByte/multimedia/property/audio.hxx>
#include <StormByte/multimedia/property/video.hxx>
#include <StormByte/multimedia/type.hxx>

#include <algorithm>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <variant>

extern "C" {
	#include <libavcodec/avcodec.h>
	#include <libavcodec/packet.h>
	#include <libavformat/avformat.h>
	#include <libavutil/mathematics.h>
	#include <libavutil/rational.h>
}

using namespace StormByte::Multimedia;
namespace FFmpeg = StormByte::Multimedia::FFmpeg;

namespace {
	std::optional<Property::Duration> TicksToPts(std::int64_t ticks, Property::AVRational timeBase) noexcept {
		if (ticks == AV_NOPTS_VALUE || timeBase.num <= 0 || timeBase.den <= 0)
			return std::nullopt;
		const std::int64_t ns = timeBase.Rescale(ticks, Property::AVRational{1, 1000000000});
		return Property::Duration{std::chrono::nanoseconds{ns}};
	}

	std::optional<Property::Duration> TicksToDuration(std::int64_t ticks, Property::AVRational timeBase) noexcept {
		if (ticks == AV_NOPTS_VALUE || ticks <= 0 || timeBase.num <= 0 || timeBase.den <= 0)
			return std::nullopt;
		const std::int64_t ns = timeBase.Rescale(ticks, Property::AVRational{1, 1000000000});
		if (ns <= 0)
			return std::nullopt;
		return Property::Duration{std::chrono::nanoseconds{ns}};
	}

	enum Type KindOf(FFmpeg::AVFormatContext& ctx, int index) {
		const auto streams = ctx.Streams();
		for (const auto& stream : streams) {
			if (stream.Index() != index)
				continue;
			const auto mapped = FFmpeg::MapProperties(stream);
			if (mapped.first)
				return Multimedia::Type::Video;
			if (mapped.second)
				return Multimedia::Type::Audio;
			return Multimedia::Type::Subtitle;
		}

		return Multimedia::Type::Unknown;
	}
}

class StormByte::Multimedia::Backend::Pipeline::Demuxer::Context {
	public:
		std::optional<StormByte::Multimedia::Backend::FileAvio> avio;
		std::optional<FFmpeg::AVFormatContext> format;
		FFmpeg::AVPacket scratch;
		std::unordered_map<int, FFmpeg::AVRational> timeBase;
		std::unordered_set<int> wanted;
};

StormByte::Multimedia::Backend::Pipeline::Demuxer::Demuxer()
: m_ctx(StormByte::Safe::MakeUnique<Context>()) {}

StormByte::Multimedia::Backend::Pipeline::Demuxer::~Demuxer() noexcept {
	Close();
}

bool StormByte::Multimedia::Backend::Pipeline::Demuxer::IsOpen() const noexcept {
	return m_ctx && m_ctx->format.has_value();
}

bool StormByte::Multimedia::Backend::Pipeline::Demuxer::Open(
	StormByte::Multimedia::Pipeline::Demuxer& owner) {
	if (!m_ctx)
		m_ctx = StormByte::Safe::MakeUnique<Context>();
	if (m_ctx->format) {
		owner.Fail("demuxer is already open");
		return false;
	}

	auto& reader = owner.Origin();
	if (!reader.IsOpen() && !reader.Open()) {
		owner.Fail("demux input reader could not open the configured origin");
		return false;
	}
	if (!reader.Rewind()) {
		owner.Fail("demux input reader could not rewind the origin before probing");
		return false;
	}

	m_ctx->avio.emplace(reader);
	if (!m_ctx->avio->Arm() || !m_ctx->avio->Context()) {
		owner.Fail("FFmpeg custom AVIO could not allocate or arm the input reader");
		m_ctx->avio.reset();
		return false;
	}

	::AVFormatContext* raw = avformat_alloc_context();
	if (!raw) {
		owner.Fail("libavformat could not allocate an input context");
		m_ctx->avio.reset();
		return false;
	}

	raw->pb = m_ctx->avio->Context();
	raw->flags |= AVFMT_FLAG_CUSTOM_IO;

	int ret = avformat_open_input(&raw, nullptr, nullptr, nullptr);
	if (ret < 0) {
		if (raw) {
			raw->pb = nullptr;
			avformat_free_context(raw);
		}
		owner.Fail(StormByte::Safe::String::ReplaceToken(
			"libavformat could not open the demux input: {}",
			static_cast<std::string_view>(FFmpeg::ErrorToString(ret))));
		m_ctx->avio.reset();
		return false;
	}

	ret = avformat_find_stream_info(raw, nullptr);
	if (ret < 0) {
		raw->pb = nullptr;
		avformat_close_input(&raw);
		owner.Fail(StormByte::Safe::String::ReplaceToken(
			"libavformat could not read input stream information: {}",
			static_cast<std::string_view>(FFmpeg::ErrorToString(ret))));
		m_ctx->avio.reset();
		return false;
	}

	bool restored = static_cast<bool>(owner.Plan());
	if (restored) {
		const auto& parameters = owner.Plan()->Snapshot().m_codecParameters;
		for (unsigned index = 0; index < raw->nb_streams; ++index) {
			auto* stream = raw->streams[index];
			if (!stream->codecpar || stream->codecpar->codec_type != AVMEDIA_TYPE_VIDEO)
				continue;
			const auto found = parameters.find(stream->index);
			if (found == parameters.end() || found->second->CodecId() != stream->codecpar->codec_id
				|| !found->second->Export(stream->codecpar)) {
				restored = false;
				break;
			}
		}
	}
	m_ctx->format = FFmpeg::AVFormatContext::WrapBorrowed(raw, !restored);

	m_ctx->timeBase.clear();
	m_ctx->wanted.clear();
	if (const auto& plan = owner.Plan(); plan) {
		for (const auto& slot : plan->Tracks()) {
			if (slot && slot->Type() != StormByte::Multimedia::Type::Attachment)
				m_ctx->wanted.insert(slot->In());
		}
	}

	const auto streams = m_ctx->format->Streams();
	for (const auto& stream : streams)
		m_ctx->timeBase[stream.Index()] = stream.TimeBase();

	if (*m_ctx->format) {
		StormByte::Safe::Vector<int> wanted;
		for (const int index : m_ctx->wanted)
			wanted.push_back(index);
		m_ctx->format->DiscardUnwanted(wanted);
	}

	return true;
}

StormByte::Safe::Shared<StormByte::Multimedia::Pipeline::Packet>
StormByte::Multimedia::Backend::Pipeline::Demuxer::Read(
	StormByte::Multimedia::Pipeline::Demuxer& owner) {
	if (!m_ctx || !m_ctx->format) {
		owner.Fail("demuxer is not open");
		return {};
	}
	for (;;) {
		const auto result = m_ctx->format->ReadPacket(m_ctx->scratch);
		if (result == FFmpeg::OperationResult::EndOfFile)
			return {};

		if (result == FFmpeg::OperationResult::TryAgain)
			continue;
		if (result != FFmpeg::OperationResult::Success) {
			owner.Fail(StormByte::Safe::String::ReplaceToken(
				"demuxer could not read packet from {}: {}",
				static_cast<std::string_view>(m_ctx->format->FormatName()),
				static_cast<std::string_view>(
					StormByte::Multimedia::FFmpeg::ErrorToString(m_ctx->format->OperationError()))));
			return {};
		}

		const int index = m_ctx->scratch.StreamIndex();
		if (!m_ctx->wanted.contains(index)) {
			m_ctx->scratch.Unref();
			continue;
		}

		if (owner.Measuring()) {
			const auto& tracks = owner.m_measureTracks;
			if (std::find(tracks.begin(), tracks.end(), index) == tracks.end()) {
				m_ctx->scratch.Unref();
				continue;
			}
		}

		FFmpeg::AVRational tb{0, 1};
		if (const auto found = m_ctx->timeBase.find(index); found != m_ctx->timeBase.end())
			tb = found->second;

		StormByte::Safe::Binary bytes;
		const auto* data = m_ctx->scratch.Data();
		const int size = m_ctx->scratch.Size();
		if (data && size > 0) {
			const auto* rawb = reinterpret_cast<const std::byte*>(data);
			bytes.assign(std::span<const std::byte>{rawb, static_cast<std::size_t>(size)});
		}

		auto holder = StormByte::Safe::MakeUnique<StormByte::Multimedia::Backend::Pipeline::Packet>();
		const auto streams = m_ctx->format->Streams();
		for (const auto& stream : streams) {
			if (stream.Index() != index)
				continue;
			holder->Parameters(stream.CodecParameters());
			break;
		}

		if (!holder->Handle()) {
			owner.Fail("out of memory retaining demuxed packet");
			return {};
		}
		std::swap(holder->Handle(), m_ctx->scratch);
		const auto pts = TicksToPts(holder->Handle().Pts(), tb);
		const auto dts = TicksToPts(holder->Handle().Dts(), tb);
		const auto duration = TicksToDuration(holder->Handle().Duration(), tb);
		const bool keyframe = (holder->Handle().Flags() & AV_PKT_FLAG_KEY) != 0;
		auto packet = owner.Wrap(
			index,
			KindOf(*m_ctx->format, index),
			StormByte::Buffer::FIFO{std::move(bytes)},
			pts,
			dts,
			duration,
			keyframe,
			std::move(holder)
		);
		m_ctx->scratch.Unref();
		if (!packet)
			continue;
		return packet;
	}
}

bool StormByte::Multimedia::Backend::Pipeline::Demuxer::Rewind(
	StormByte::Multimedia::Pipeline::Demuxer& owner) {
	if (!m_ctx || !m_ctx->format) {
		owner.Fail("demuxer is not open");
		return false;
	}
	if (m_ctx->format->SeekStart() != FFmpeg::OperationResult::Success) {
		owner.Fail(StormByte::Safe::String::ReplaceToken(
			"demuxer could not rewind {} to its origin: {}",
			static_cast<std::string_view>(m_ctx->format->FormatName()),
			static_cast<std::string_view>(
				StormByte::Multimedia::FFmpeg::ErrorToString(m_ctx->format->OperationError()))));
		return false;
	}
	return true;
}

StormByte::Safe::Unique<StormByte::Multimedia::Backend::Pipeline::Decoder>
StormByte::Multimedia::Backend::Pipeline::Demuxer::OpenDecoder(
	StormByte::Multimedia::Pipeline::Demuxer&,
	StormByte::Multimedia::Pipeline::Decoder& decoder) {
	if (!m_ctx || !m_ctx->format) {
		decoder.Fail("demuxer is not open");
		return {};
	}

	std::optional<FFmpeg::AVCodecParameters> params;
	std::optional<Stream::Properties> mapped;
	FFmpeg::AVRational timeBase{0, 1};
	bool found = false;
	const auto streams = m_ctx->format->Streams();
	for (const auto& stream : streams) {
		if (stream.Index() != decoder.Index())
			continue;
		params = stream.CodecParameters();
		mapped = FFmpeg::MapProperties(stream);
		timeBase = stream.TimeBase();
		found = true;
		break;
	}

	if (!found || !params.has_value()) {
		decoder.Fail("stream index out of range");
		return {};
	}

	const auto& implementation = decoder.Implementation();
	const ::AVCodec* codec = implementation
		? avcodec_find_decoder_by_name(implementation->data())
		: avcodec_find_decoder(static_cast<::AVCodecID>(params->CodecId()));
	if (!codec) {
		decoder.Fail(implementation ? "decoder implementation is unavailable" : "decoder is unavailable");
		return {};
	}
	if (codec->id != static_cast<::AVCodecID>(params->CodecId())) {
		decoder.Fail("decoder implementation does not match source codec");
		return {};
	}
	const bool video = params->CodecType() == AVMEDIA_TYPE_VIDEO;
	const auto decoderName = codec->name ? std::string_view{codec->name} : std::string_view{};
	const auto hardwareName = [&](std::string_view name) noexcept {
		const auto ends = [&](std::string_view suffix) noexcept {
			return name.size() >= suffix.size() && name.substr(name.size() - suffix.size()) == suffix;
		};
		return ends("_cuvid") || ends("_qsv") || ends("_vaapi") || ends("_v4l2m2m")
			|| ends("_mediacodec") || ends("_videotoolbox") || ends("_d3d11va")
			|| ends("_dxva2") || ends("_vulkan") || ends("_amf");
	};
	const bool frameThreads = (codec->capabilities & AV_CODEC_CAP_FRAME_THREADS) != 0;
	const bool sliceThreads = (codec->capabilities & AV_CODEC_CAP_SLICE_THREADS) != 0;
	// Frame threading keeps one decoder context per thread. HEVC returns
	// ENOMEM above 16 on a 4K picture, and those threads stall on references
	// so a single 4K frame never fills the machine. Slice threading (WPP)
	// shares one context and scales across the rows, so it takes the budget.
	// H.264 slice threading is unreliable above 16. Frame-only codecs stay
	// on frame threads, capped at 16.
	constexpr unsigned kFrameThreads = 16;
	const auto plan = decoder.Plan();
	const unsigned budget = plan ? Ceiling::CpuBudget(*plan) : Ceiling::MaxThreads();
	unsigned threadCount = 1;
	int threadType = FF_THREAD_FRAME;
	if (video && !hardwareName(decoderName) && sliceThreads
		&& codec->id != AV_CODEC_ID_H264) {
		threadType = FF_THREAD_SLICE;
		threadCount = std::max(budget, 1u);
	} else if (video && !hardwareName(decoderName) && (sliceThreads || frameThreads)) {
		threadType = sliceThreads ? FF_THREAD_SLICE : FF_THREAD_FRAME;
		threadCount = std::min(budget, kFrameThreads);
	}
	auto opened = FFmpeg::AVDecoder::Open(
		const_cast<::AVCodec*>(codec), *params, *m_ctx->format, decoder.Index(),
		static_cast<int>(threadCount), decoder.Acceleration(), threadType);
	if (!opened.has_value()) {
		decoder.Fail(opened.error()->what());
		return {};
	}
	if (opened->HardwareFallback())
		decoder.HardwareFallback();
	if (mapped.has_value() && mapped->first) {
		return StormByte::Safe::MakeUnique<Detail::Decoder::Video>(
			std::move(opened.value()), timeBase,
			*mapped->first);
	}

	if (mapped.has_value() && mapped->second) {
		return StormByte::Safe::MakeUnique<Detail::Decoder::Audio>(
			std::move(opened.value()), timeBase,
			*mapped->second);
	}

	return StormByte::Safe::MakeUnique<Detail::Decoder::Subtitle>(
		std::move(opened.value()), timeBase);
}

bool StormByte::Multimedia::Backend::Pipeline::Demuxer::CloneStream(
	int index, ::AVCodecParameters*& params, FFmpeg::AVRational& timeBase,
	FFmpeg::AVRational& averageFrameRate) {
	params = nullptr;
	timeBase = FFmpeg::AVRational{0, 1};
	averageFrameRate = FFmpeg::AVRational{0, 1};
	if (!m_ctx || !m_ctx->format)
		return false;
	const auto streams = m_ctx->format->Streams();
	for (const auto& stream : streams) {
		if (stream.Index() != index)
			continue;
		auto wrapped = stream.CodecParameters();
		if (!wrapped)
			return false;
		params = avcodec_parameters_alloc();
		if (!params)
			return false;
		if (!wrapped.Export(params)) {
			avcodec_parameters_free(&params);
			return false;
		}

		timeBase = stream.TimeBase();
		averageFrameRate = stream.AverageFrameRateRational();
		return true;
	}

	return false;
}

void StormByte::Multimedia::Backend::Pipeline::Demuxer::Close() noexcept {
	if (!m_ctx)
		return;
	m_ctx->format.reset();
	m_ctx->avio.reset();
	m_ctx->timeBase.clear();
	m_ctx->wanted.clear();
}
