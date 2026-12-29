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

#include <StormByte/multimedia/backend/pipeline/ceiling.hxx>
#include <StormByte/multimedia/pipeline/config/audio.hxx>
#include <StormByte/multimedia/pipeline/config/subtitle.hxx>
#include <StormByte/multimedia/pipeline/config/video.hxx>
#include <StormByte/multimedia/stream.hxx>
#include <StormByte/multimedia/type.hxx>
#include <StormByte/system/host.hxx>

#include <StormByte/multimedia/pipeline/buffering.hxx>
#include <StormByte/byte_size.hxx>

#include <algorithm>
#include <cstdint>
#include <limits>

using StormByte::Multimedia::Type;
using StormByte::Multimedia::Pipeline::Producer;
using StormByte::Multimedia::Pipeline::Track;
namespace Config = StormByte::Multimedia::Pipeline::Config;

namespace {
	bool Encodes(const Track& track) noexcept {
		const auto* cfg = track.Config();
		if (!cfg)
			return false;
		if (const auto* video = dynamic_cast<const Config::Video*>(cfg))
			return video->Codec() != nullptr;
		if (const auto* audio = dynamic_cast<const Config::Audio*>(cfg))
			return audio->Codec() != nullptr;
		if (const auto* sub = dynamic_cast<const Config::Subtitle*>(cfg))
			return sub->Codec() != nullptr;
		return false;
	}

	std::size_t HostAvailableRam() noexcept {
		const auto available = static_cast<std::size_t>(
			StormByte::System::Host::AvailableMemory());
		return available == 0 ? 8ull * 1024ull * 1024ull * 1024ull : available;
	}

	// Compressed packets and remux audio. Measured on mixed encode+remux jobs:
	// a cap of 32 (32 OS-visible logical processors) lets remux tracks
	// run tens of seconds of PTS ahead of the video encode and dump 16–32
	// packets into the muxer between two encoder outputs. A cap of 4 cuts the
	// dump but multiplies Remuxer/Muxer wait/wake with no RSS or CPU gain.
	// Eight is one short audio burst (~250 ms at 32 ms/packet) and keeps the
	// muxer from sleeping on an empty video slot while audio floods.
	std::size_t CheapPackets() noexcept {
		return 8;
	}

	std::size_t RemuxPackets() noexcept {
		return CheapPackets();
	}

	// One compressed packet or decoded audio block. Small enough that a few
	// dozen items stay inside a second, large enough that a byte allowance
	// is not turned into hundreds of thousands of slots.
	constexpr std::size_t PacketBytes = 16 * 1024;
	constexpr std::size_t PacketCap = 32;
	// About ten seconds at 24 fps, four seconds at 60. Lookahead fits;
	// a 2 GiB allowance cannot queue minutes of decoded frames.
	constexpr std::size_t VideoCap = 240;
}

namespace StormByte::Multimedia::Backend::Pipeline {
	std::size_t Ceiling::VideoFrameBytes(const Multimedia::Pipeline::Plan& plan) noexcept {
		// Constructor leaves the snapshot empty when the source cannot be
		// probed or the destination container is unknown. Snapshot() is then
		// undefined.
		if (!plan.m_snapshot)
			return 0;
		std::uint64_t bytes = 0;
		for (const auto& stream : plan.Snapshot().Streams()) {
			const auto video = stream.Video();
			if (!video)
				continue;
			const auto& resolution = video->Resolution();
			const auto width = static_cast<std::uint64_t>(resolution.Width());
			const auto height = static_cast<std::uint64_t>(resolution.Height());
			if (width == 0 || height == 0 || width > std::numeric_limits<std::uint64_t>::max() / height)
				continue;
			const auto pixels = width * height;
			// Two bytes per pixel covers yuv420 (1.5) and 10-bit planar (~2).
			// Heavier formats still cannot pass the shared budget: admission
			// charges the real frame weight.
			if (pixels > std::numeric_limits<std::uint64_t>::max() / 2)
				continue;
			bytes = std::max(bytes, pixels * 2);
		}
		return static_cast<std::size_t>(std::min<std::uint64_t>(bytes,
			std::numeric_limits<std::size_t>::max()));
	}

	std::size_t Ceiling::AvailableRam() noexcept {
		return HostAvailableRam();
	}

	std::size_t Ceiling::MemoryFrames(Multimedia::Pipeline::ResourceUsage usage,
		std::size_t availableRam, std::size_t frameBytes, std::size_t queues,
		std::size_t fullFrames) noexcept {
		using Usage = Multimedia::Pipeline::ResourceUsage;
		if (usage == Usage::Full)
			return std::max<std::size_t>(2, fullFrames);
		const std::size_t mib = 1024ull * 1024ull;
		const std::size_t maximum = (usage == Usage::Low ? 256 : 2048) * mib;
		const auto reservation = std::min(availableRam / 8, maximum);
		const auto capacity = reservation / std::max<std::size_t>(queues, 1)
			/ std::max<std::size_t>(frameBytes, 1);
		return std::max<std::size_t>(2, std::min(ResourceFrames(usage, fullFrames), capacity));
	}

	std::size_t Ceiling::BudgetedItems(std::size_t profile, std::size_t allowance,
		std::size_t itemBytes, std::size_t cap) noexcept {
		if (allowance == 0 || itemBytes == 0)
			return profile;
		const auto fit = allowance / itemBytes;
		if (fit >= profile)
			return std::min(std::max<std::size_t>(cap, 2), std::max(fit, std::size_t{2}));
		return std::max(fit, std::size_t{2});
	}

	std::size_t Ceiling::Allowance(const Multimedia::Pipeline::Plan& plan) noexcept {
		const auto& policy = plan.Buffering();
		if (const auto& perQueue = policy.QueueBytes(); perQueue.has_value()) {
			const std::size_t bytes = static_cast<std::size_t>(perQueue.value());
			if (bytes > 0)
				return bytes;
		}
		const auto snapshot = policy.Budget().Snapshot();
		if (!snapshot.Limited)
			return 0;
		const std::size_t limit = static_cast<std::size_t>(snapshot.Limit);
		if (limit == 0)
			return 0;
		std::size_t lanes = 0;
		for (const auto& track : plan.Tracks())
			if (track && (track->Type() == Type::Video || track->Type() == Type::Audio))
				++lanes;
		const auto queues = std::max<std::size_t>(lanes, 1) * 3;
		return std::max<std::size_t>(limit / queues, 1);
	}

	StormByte::Multimedia::Pipeline::BufferingPolicy Ceiling::AdmitOneItem(
		const Multimedia::Pipeline::Plan& plan,
		StormByte::Multimedia::Pipeline::BufferingPolicy policy) noexcept {
		const auto frame = VideoFrameBytes(plan);
		if (frame == 0)
			return policy;
		const auto& limit = policy.QueueBytes();
		if (!limit.has_value())
			return policy;
		const StormByte::ByteSize floor{frame};
		if (limit.value() >= floor)
			return policy;
		policy.QueueBytes(floor);
		return policy;
	}

	std::size_t Ceiling::VideoFrames(const Multimedia::Pipeline::Plan& plan,
		std::size_t fullFrames) noexcept {
		using Usage = Multimedia::Pipeline::ResourceUsage;
		if (const auto allowance = Allowance(plan)) {
			const auto profile = plan.Resources() == Usage::Full
				? std::max<std::size_t>(2, fullFrames)
				: ResourceFrames(plan.Resources(), fullFrames);
			if (const auto weight = VideoFrameBytes(plan))
				return BudgetedItems(profile, allowance, weight, VideoCap);
			return profile;
		}
		if (plan.Resources() == Usage::Full)
			return std::max<std::size_t>(2, fullFrames);
		std::size_t lanes = 0;
		std::size_t frameBytes = 64ull * 1024ull * 1024ull;
		for (const auto& track : plan.Tracks())
			if (track && track->Type() == Type::Video)
				++lanes;
		if (plan.m_snapshot) {
			for (const auto& stream : plan.Snapshot().Streams()) {
				const auto video = stream.Video();
				if (!video)
					continue;
				const auto& resolution = video->Resolution();
				// Eight bytes/pixel covers common high-depth planar RGB/YUV plus padding.
				frameBytes = std::max(frameBytes,
					static_cast<std::size_t>(resolution.Width()) * resolution.Height() * 8);
			}
		}
		return MemoryFrames(plan.Resources(), AvailableRam(), frameBytes,
			std::max<std::size_t>(lanes, 1) * 3, fullFrames);
	}

	unsigned Ceiling::VmafThreads(Multimedia::Pipeline::ResourceUsage usage,
		unsigned requested, std::size_t availableRam, std::size_t pixels,
		std::size_t lanes) noexcept {
		using Usage = Multimedia::Pipeline::ResourceUsage;
		if (usage == Usage::Full)
			return std::max(requested, 1u);
		const std::size_t mib = 1024ull * 1024ull;
		// 4K 10-bit measurements reserve about 640 MiB per extractor worker.
		const std::size_t perWorker = std::max<std::size_t>(32 * mib, pixels * 80);
		const std::size_t fraction = usage == Usage::Low ? 16 : 4;
		const auto memory = availableRam / fraction / std::max<std::size_t>(lanes, 1) / perWorker;
		const unsigned maximum = usage == Usage::Low ? 1 : std::max(requested, 1u);
		return static_cast<unsigned>(std::max<std::size_t>(1,
			std::min<std::size_t>({std::max(requested, 1u), maximum, memory})));
	}

	const Multimedia::Pipeline::Track* Ceiling::TrackByIn(
		const StormByte::Safe::Shared<const Multimedia::Pipeline::Plan>& plan, int origin) noexcept {
		if (!plan)
			return nullptr;
		for (const auto& held : plan->Tracks()) {
			if (held && held->In() == origin)
				return held.get();
		}
		return nullptr;
	}

	unsigned Ceiling::MaxThreads() noexcept {
		static const unsigned cached = [] {
			const unsigned n = StormByte::System::Host::CPU().LogicalProcessors();
			return n < 1 ? 1u : n;
		}();
		return cached;
	}

	unsigned Ceiling::ResourceThreads(Multimedia::Pipeline::ResourceUsage usage,
		unsigned available) noexcept {
		if (available < 1)
			available = 1;
		switch (usage) {
			case Multimedia::Pipeline::ResourceUsage::Full:
				return available;
			case Multimedia::Pipeline::ResourceUsage::Medium:
				return std::max(available * 60 / 100, 1u);
			case Multimedia::Pipeline::ResourceUsage::Low:
				return std::max(available * 40 / 100, 1u);
		}
		return available;
	}

	unsigned Ceiling::CpuBudget(const Multimedia::Pipeline::Plan& plan) noexcept {
		if (const unsigned budget = plan.ThreadBudget())
			return budget;
		return ResourceThreads(plan.Resources(), MaxThreads());
	}

	unsigned Ceiling::StageThreads(Multimedia::Pipeline::ResourceUsage usage,
		unsigned available, std::size_t stages) noexcept {
		if (usage == Multimedia::Pipeline::ResourceUsage::Full)
			return 0;
		const unsigned budget = ResourceThreads(usage, available);
		if (stages == 0)
			return budget;
		return std::max(static_cast<unsigned>(budget / stages), 1u);
	}

	unsigned Ceiling::StageThreads(const Multimedia::Pipeline::Plan& plan,
		unsigned available) noexcept {
		std::size_t lanes = 0;
		for (const auto& track : plan.Tracks()) {
			if (track && Encodes(*track))
				++lanes;
		}
		return StageThreads(plan.Resources(), available, lanes * 2);
	}

	unsigned Ceiling::SvtParallelismLevel(unsigned threads) noexcept {
		// SVT-AV1 4.2 selects levels from processor-count ranges
		// 1, 2, 5, 11, 23 and >23. These are levels, not worker counts.
		if (threads <= 1)
			return 1;
		if (threads <= 2)
			return 2;
		if (threads <= 5)
			return 3;
		if (threads <= 11)
			return 4;
		if (threads <= 23)
			return 5;
		return 6;
	}

	std::size_t Ceiling::ResourceFrames(Multimedia::Pipeline::ResourceUsage usage,
		std::size_t fullFrames) noexcept {
		switch (usage) {
			case Multimedia::Pipeline::ResourceUsage::Full:
				return fullFrames;
			case Multimedia::Pipeline::ResourceUsage::Medium:
				return std::max<std::size_t>((fullFrames + 1) / 2, 2);
			case Multimedia::Pipeline::ResourceUsage::Low:
				return std::max<std::size_t>((fullFrames + 3) / 4, 2);
		}
		return fullFrames;
	}

	Ceiling::Ceiling(StormByte::Safe::Shared<const Multimedia::Pipeline::Plan> plan,
		Multimedia::Pipeline::Producer producer,
		const Multimedia::Pipeline::Track& track) noexcept
	: m_frames(0), m_packets(0), m_park(0) {
		if (!plan || plan->Tracks().empty())
			std::abort();
		if (track.Type() == Type::Attachment || track.Type() == Type::Unknown)
			return;
		const bool encode = Encodes(track);
		const bool video = track.Type() == Type::Video;
		const bool audio = track.Type() == Type::Audio;
		const auto& buffering = plan->Buffering();
		const auto allowance = Allowance(*plan);
		const auto scale = [&](std::size_t profile) noexcept {
			return BudgetedItems(profile, allowance, PacketBytes, PacketCap);
		};
		const std::size_t cheap = scale(ResourceFrames(plan->Resources(), CheapPackets()));
		const std::size_t remux = scale(ResourceFrames(plan->Resources(), RemuxPackets()));
		const std::size_t packets = buffering.Packets().Resolve(remux);
		const std::size_t videoFrames = buffering.VideoFrames().Resolve(VideoFrames(*plan));
		const std::size_t audioFrames = buffering.AudioFrames().Resolve(cheap);
		const std::size_t demuxPending = buffering.DemuxPending().Resolve(remux);
		switch (producer) {
			case Producer::Demuxer:
				// Keep the demux output hopper and its separate park cap
				// independently configurable.
				m_packets = packets;
				m_park = demuxPending;
				break;
			case Producer::Decoder:
				if (video) {
					m_frames = videoFrames;
					m_packets = buffering.Packets().Resolve(m_frames);
				}
				else {
					m_packets = packets;
					if (audio)
						m_frames = audioFrames;
				}
				break;
			case Producer::Encoder:
				if (!encode)
					break;
				if (video) {
					// Raw in = lookahead. Encoded out is cheap; keep it on the
					// remux budget so the muxer does not buffer a second of
					// compressed video while waiting on other tracks.
					m_frames = videoFrames;
					m_packets = packets;
				}
				else {
					m_packets = packets;
					if (audio)
						m_frames = audioFrames;
				}
				break;
			case Producer::Remuxer:
				m_packets = packets;
				break;
			case Producer::Muxer:
				m_packets = packets;
				break;
			case Producer::Filter:
				if (!encode)
					break;
				if (video)
					m_frames = videoFrames;
				else
					m_packets = audio ? audioFrames : packets;
				break;
			case Producer::Filters:
			case Producer::Route:
				break;
		}
	}

	StormByte::Size Ceiling::Frames() const noexcept {
		return m_frames;
	}

	StormByte::Size Ceiling::Packets() const noexcept {
		return m_packets;
	}

	StormByte::Size Ceiling::Park() const noexcept {
		return m_park;
	}
}
