#include "helpers.hxx"

#include <StormByte/multimedia/backend/pipeline/ceiling.hxx>
#include <StormByte/multimedia/pipeline/config/video.hxx>
#include <StormByte/buffer/byte_budget.hxx>
#include <StormByte/byte_size.hxx>
#include <StormByte/multimedia/pipeline/buffering.hxx>
#include <StormByte/multimedia/pipeline/track.hxx>
#include <StormByte/multimedia/registry.hxx>

#include <array>
#include <cstdint>
#include <fstream>
#include <stdexcept>
#include <string>

using namespace StormByte::Multimedia;
using namespace StormByte::Multimedia::Pipeline;
using StormByte::Multimedia::Backend::Pipeline::Ceiling;

namespace {
#ifdef __linux__
	std::uint64_t ReadCalls() {
		std::ifstream input("/proc/self/io");
		std::string key;
		std::uint64_t value = 0;
		while (input >> key >> value) {
			if (key == "syscr:")
				return value;
		}
		throw std::runtime_error("cannot read syscr from /proc/self/io");
	}
#endif

	int test_packet_ceilings_do_not_query_memory() {
		auto plan = StormByte::Safe::MakeShared<Plan>(
			TestLocation(FixturePath("video/anime_like.mkv")),
			TestLocation(OutputPath("pipeline/ceiling-unused.mkv")), 2000000000LL);
		plan->add(Track{0, StormByte::Multimedia::Type::Video});
		plan->add(Track{1, StormByte::Multimedia::Type::Audio});
#ifdef __linux__
		const auto before = ReadCalls();
#endif
		for (int iteration = 0; iteration < 1000; ++iteration) {
			for (const auto& track : plan->Tracks()) {
				for (const auto producer : std::array{Producer::Demuxer, Producer::Remuxer, Producer::Muxer}) {
					const Ceiling ceiling{plan, producer, *track};
					TEST_REQUIRE(ceiling.Frames() == 0);
					TEST_REQUIRE(ceiling.Packets() == 8);
					TEST_REQUIRE(ceiling.Park() == (producer == Producer::Demuxer ? 8 : 0));
				}
			}
		}
#ifdef __linux__
		TEST_REQUIRE(ReadCalls() - before < 10);
#endif
		const Ceiling decodedVideo{plan, Producer::Decoder, plan->Tracks()[0]};
		TEST_REQUIRE(decodedVideo.Frames() >= 2 && decodedVideo.Frames() <= 32);
		TEST_REQUIRE(decodedVideo.Packets() == decodedVideo.Frames());
		const Ceiling decodedAudio{plan, Producer::Decoder, plan->Tracks()[1]};
		TEST_REQUIRE(decodedAudio.Frames() == 8 && decodedAudio.Packets() == 8);
		const auto fullFrames = decodedVideo.Frames();
		plan->Resources(ResourceUsage::Medium);
		const Ceiling mediumVideo{plan, Producer::Decoder, plan->Tracks()[0]};
		TEST_REQUIRE(mediumVideo.Frames() >= 2 && mediumVideo.Frames() <= fullFrames);
		TEST_REQUIRE(mediumVideo.Packets() == mediumVideo.Frames());
		plan->Resources(ResourceUsage::Low);
		const Ceiling lowVideo{plan, Producer::Decoder, plan->Tracks()[0]};
		TEST_REQUIRE(lowVideo.Frames() >= 2 && lowVideo.Frames() <= mediumVideo.Frames());
		TEST_REQUIRE(lowVideo.Packets() == lowVideo.Frames());
		const auto codec = Registry::Instance().FindCodec("VP9");
		TEST_REQUIRE(codec);
		Config::Video video;
		video.Codec(codec->get());
		Track encoded{2, std::move(video)};
		for (const auto usage : {ResourceUsage::Full, ResourceUsage::Medium, ResourceUsage::Low}) {
			plan->Resources(usage);
			const auto expected = Ceiling::VideoFrames(*plan);
			const auto packets = Ceiling::ResourceFrames(usage, 8);
			for (const auto producer : {Producer::Decoder, Producer::Encoder, Producer::Filter}) {
				const Ceiling cap{plan, producer, encoded};
				TEST_REQUIRE(cap.Frames() == expected);
			}
			for (const auto producer : {Producer::Demuxer, Producer::Remuxer, Producer::Muxer}) {
				const Ceiling cap{plan, producer, encoded};
				TEST_REQUIRE(cap.Packets() == packets);
			}
			const Ceiling audio{plan, Producer::Decoder, plan->Tracks()[1]};
			TEST_REQUIRE(audio.Frames() == packets);
		}
		return 0;
	}

	int test_resource_budget_resolution_and_minima() {
		using Usage = ResourceUsage;
		TEST_REQUIRE(Ceiling::MaxThreads() >= 1);
		TEST_REQUIRE(Ceiling::AvailableRam() > 0);
		TEST_REQUIRE(Ceiling::ResourceThreads(Usage::Full, 0) == 1);
		TEST_REQUIRE(Ceiling::ResourceThreads(Usage::Full, 16) == 16);
		TEST_REQUIRE(Ceiling::ResourceThreads(Usage::Medium, 1) == 1);
		TEST_REQUIRE(Ceiling::ResourceThreads(Usage::Medium, 8) == 4);
		TEST_REQUIRE(Ceiling::ResourceThreads(Usage::Medium, 9) == 5);
		TEST_REQUIRE(Ceiling::ResourceThreads(Usage::Medium, 32) == 19);
		TEST_REQUIRE(Ceiling::ResourceThreads(Usage::Low, 1) == 1);
		TEST_REQUIRE(Ceiling::ResourceThreads(Usage::Low, 8) == 3);
		TEST_REQUIRE(Ceiling::ResourceThreads(Usage::Low, 32) == 12);
		TEST_REQUIRE(Ceiling::StageThreads(Usage::Full, 8, 4) == 0);
		TEST_REQUIRE(Ceiling::StageThreads(Usage::Medium, 8, 4) == 1);
		TEST_REQUIRE(Ceiling::StageThreads(Usage::Low, 16, 2) == 3);
		TEST_REQUIRE(Ceiling::StageThreads(Usage::Low, 16, 0) == 6);
		TEST_REQUIRE(Ceiling::SvtParallelismLevel(0) == 1);
		TEST_REQUIRE(Ceiling::SvtParallelismLevel(1) == 1);
		TEST_REQUIRE(Ceiling::SvtParallelismLevel(2) == 2);
		TEST_REQUIRE(Ceiling::SvtParallelismLevel(3) == 3);
		TEST_REQUIRE(Ceiling::SvtParallelismLevel(5) == 3);
		TEST_REQUIRE(Ceiling::SvtParallelismLevel(6) == 4);
		TEST_REQUIRE(Ceiling::SvtParallelismLevel(11) == 4);
		TEST_REQUIRE(Ceiling::SvtParallelismLevel(12) == 5);
		TEST_REQUIRE(Ceiling::SvtParallelismLevel(23) == 5);
		TEST_REQUIRE(Ceiling::SvtParallelismLevel(24) == 6);
		TEST_REQUIRE(Ceiling::ResourceFrames(Usage::Full, 27) == 27);
		TEST_REQUIRE(Ceiling::ResourceFrames(Usage::Medium, 27) == 14);
		TEST_REQUIRE(Ceiling::ResourceFrames(Usage::Low, 27) == 7);
		TEST_REQUIRE(Ceiling::ResourceFrames(Usage::Medium, 2) == 2);
		TEST_REQUIRE(Ceiling::ResourceFrames(Usage::Low, 0) == 2);
		constexpr std::size_t gib = 1024ull * 1024ull * 1024ull;
		constexpr std::size_t mib = 1024ull * 1024ull;
		TEST_REQUIRE(Ceiling::MemoryFrames(Usage::Full, 64 * gib, 64 * mib, 3, 27) == 27);
		TEST_REQUIRE(Ceiling::MemoryFrames(Usage::Medium, 64 * gib, 64 * mib, 3, 27) == 10);
		TEST_REQUIRE(Ceiling::MemoryFrames(Usage::Low, 64 * gib, 64 * mib, 3, 27) == 2);
		TEST_REQUIRE(Ceiling::MemoryFrames(Usage::Full, gib, 64 * mib, 3, 27) == 27);
		TEST_REQUIRE(Ceiling::MemoryFrames(Usage::Full, 64 * gib, 64 * mib, 6, 27) == 27);
		TEST_REQUIRE(Ceiling::MemoryFrames(Usage::Full, 0, 0, 0, 0) == 2);
		constexpr std::size_t pixels = 3840ull * 2160ull;
		TEST_REQUIRE(Ceiling::VmafThreads(Usage::Full, 64, 64 * gib, pixels, 1) == 64);
		TEST_REQUIRE(Ceiling::VmafThreads(Usage::Medium, 64, 64 * gib, pixels, 1) == 25);
		TEST_REQUIRE(Ceiling::VmafThreads(Usage::Low, 64, 64 * gib, pixels, 1) == 1);
		TEST_REQUIRE(Ceiling::VmafThreads(Usage::Full, 64, 4 * gib, pixels, 1) == 64);
		TEST_REQUIRE(Ceiling::VmafThreads(Usage::Medium, 64, 8 * gib, pixels, 1) == 3);
		TEST_REQUIRE(Ceiling::VmafThreads(Usage::Medium, 2, 64 * gib, pixels, 1) == 2);
		TEST_REQUIRE(Ceiling::VmafThreads(Usage::Medium, 16, 64 * gib, pixels, 2) == 12);
		TEST_REQUIRE(Ceiling::VmafThreads(Usage::Medium, 16, 0, pixels, 1) == 1);
		TEST_REQUIRE(Ceiling::MemoryFrames(Usage::Medium, 8 * gib, 64 * mib, 3, 32) == 5);
		TEST_REQUIRE(Ceiling::MemoryFrames(Usage::Low, 8 * gib, 64 * mib, 3, 32) == 2);
		TEST_REQUIRE(Ceiling::VmafThreads(Usage::Full, 64, 8 * gib, pixels, 2) == 64);
		TEST_REQUIRE(Ceiling::VmafThreads(Usage::Full, 64, 8 * gib, pixels * 4, 1) == 64);
		TEST_REQUIRE(Ceiling::VmafThreads(Usage::Full, 0, 0, 0, 0) == 1);
		return 0;
	}

	int test_full_resources_keep_bounded_video_capacity() {
		using Usage = ResourceUsage;
		auto plan = StormByte::Safe::MakeShared<Plan>(
			TestLocation(FixturePath("video/anime_like.mkv")),
			TestLocation(OutputPath("pipeline/full-ceiling-unused.mkv")), 2000000000LL);
		plan->add(Track{0, StormByte::Multimedia::Type::Video});
		plan->add(Track{0, StormByte::Multimedia::Type::Video});
#ifdef __linux__
		const auto before = ReadCalls();
#endif
		for (int iteration = 0; iteration < 1000; ++iteration) {
			TEST_REQUIRE(Ceiling::VideoFrames(*plan) == 27);
			TEST_REQUIRE(Ceiling::VideoFrames(*plan, 32) == 32);
			TEST_REQUIRE(Ceiling::VideoFrames(*plan, 0) == 2);
		}
#ifdef __linux__
		TEST_REQUIRE(ReadCalls() - before < 10);
#endif
		for (const std::size_t ram : {0ull, 1024ull * 1024ull * 1024ull}) {
			TEST_REQUIRE(Ceiling::MemoryFrames(Usage::Full, ram, 256 * 1024 * 1024, 12, 27) == 27);
			TEST_REQUIRE(Ceiling::MemoryFrames(Usage::Full, ram, 256 * 1024 * 1024, 12, 32) == 32);
			TEST_REQUIRE(Ceiling::VmafThreads(Usage::Full, 32, ram, 7680 * 4320, 4) == 32);
			TEST_REQUIRE(Ceiling::VmafThreads(Usage::Full, 2, ram, 7680 * 4320, 4) == 2);
		}
		return 0;
	}

	int test_buffering_policy_overrides_are_independent() {
		auto plan = StormByte::Safe::MakeShared<Plan>(
			TestLocation(FixturePath("video/anime_like.mkv")),
			TestLocation(OutputPath("pipeline/buffering-policy-unused.mkv")), 2000000000LL);
		plan->add(Track{0, StormByte::Multimedia::Type::Video});
		plan->add(Track{1, StormByte::Multimedia::Type::Audio});

		BufferingPolicy policy;
		TEST_REQUIRE(policy.Valid());
		policy.VideoFrames(QueueLimit::Bounded(6));
		policy.AudioFrames(QueueLimit::Bounded(3));
		policy.Packets(QueueLimit::Bounded(5));
		policy.DemuxPending(QueueLimit::Bounded(2));
		TEST_REQUIRE(policy.Valid());
		TEST_REQUIRE(plan->Buffering(policy));

		const auto& video = plan->Tracks()[0];
		const auto& audio = plan->Tracks()[1];
		const Ceiling decodedVideo{plan, Producer::Decoder, video};
		TEST_REQUIRE(decodedVideo.Frames() == 6);
		TEST_REQUIRE(decodedVideo.Packets() == 5);
		const Ceiling decodedAudio{plan, Producer::Decoder, audio};
		TEST_REQUIRE(decodedAudio.Frames() == 3);
		TEST_REQUIRE(decodedAudio.Packets() == 5);
		const Ceiling demux{plan, Producer::Demuxer, video};
		TEST_REQUIRE(demux.Packets() == 5);
		TEST_REQUIRE(demux.Park() == 2);

		policy.VideoFrames(QueueLimit::Unlimited());
		TEST_REQUIRE(policy.Valid());
		TEST_REQUIRE(plan->Buffering(policy));
		const Ceiling unlimitedVideo{plan, Producer::Decoder, video};
		TEST_REQUIRE(unlimitedVideo.Frames() == 0);

		policy.VideoFrames(QueueLimit::Bounded(1));
		TEST_REQUIRE(!policy.Valid());
		TEST_REQUIRE(!plan->Buffering(policy));
		TEST_REQUIRE(plan->Buffering().VideoFrames().GetMode() == QueueLimit::Mode::Unlimited);
		return 0;
	}

	int test_budget_scales_automatic_queues_both_ways() {
		constexpr std::size_t mib = 1024ull * 1024ull;
		TEST_REQUIRE(Ceiling::BudgetedItems(27, 0, 512 * 1024, 240) == 27);
		TEST_REQUIRE(Ceiling::BudgetedItems(27, 64 * mib, 512 * 1024, 240) == 128);
		TEST_REQUIRE(Ceiling::BudgetedItems(27, 64 * mib, 16 * mib, 240) == 4);
		TEST_REQUIRE(Ceiling::BudgetedItems(27, 1024, 16 * mib, 240) == 2);
		TEST_REQUIRE(Ceiling::BudgetedItems(8, 64 * mib, 16 * 1024, 32) == 32);
		TEST_REQUIRE(Ceiling::BudgetedItems(8, 32 * 1024, 16 * 1024, 32) == 2);
		TEST_REQUIRE(Ceiling::BudgetedItems(8, 0, 16 * 1024, 32) == 8);

		auto plan = StormByte::Safe::MakeShared<Plan>(
			TestLocation(FixturePath("video/anime_like.mkv")),
			TestLocation(OutputPath("pipeline/budget-ceiling-unused.mkv")), 2000000000LL);
		plan->add(Track{0, StormByte::Multimedia::Type::Video});
		plan->add(Track{1, StormByte::Multimedia::Type::Audio});
		const auto profile = Ceiling::VideoFrames(*plan);
		TEST_REQUIRE(profile == 27);
		TEST_REQUIRE(Ceiling::Allowance(*plan) == 0);

		BufferingPolicy wide;
		wide.QueueBytes(StormByte::ByteSize{64 * mib});
		wide.Budget(StormByte::Buffer::ByteBudget{StormByte::ByteSize{256 * mib}});
		TEST_REQUIRE(plan->Buffering(wide));
		TEST_REQUIRE(Ceiling::Allowance(*plan) == 64 * mib);
		const auto wideFrames = Ceiling::VideoFrames(*plan);
		const Ceiling wideDemux{plan, Producer::Demuxer, plan->Tracks()[0]};
		TEST_REQUIRE(wideFrames >= 2 && wideFrames <= 240);
		TEST_REQUIRE(wideDemux.Packets() == 32);
		TEST_REQUIRE(wideDemux.Park() == 32);

		BufferingPolicy tight;
		tight.QueueBytes(StormByte::ByteSize{1});
		TEST_REQUIRE(plan->Buffering(tight));
		const auto tightFrames = Ceiling::VideoFrames(*plan);
		const Ceiling tightDemux{plan, Producer::Demuxer, plan->Tracks()[0]};
		TEST_REQUIRE(tightDemux.Packets() == 2);
		TEST_REQUIRE(tightDemux.Park() == 2);
		if (tightFrames != profile)
			TEST_REQUIRE(tightFrames == 2);
		const auto fitted = Ceiling::AdmitOneItem(*plan, tight);
		TEST_REQUIRE(fitted.QueueBytes().has_value());
		if (tightFrames != profile)
			TEST_REQUIRE(static_cast<std::size_t>(fitted.QueueBytes().value()) > 1);
		else
			TEST_REQUIRE(static_cast<std::size_t>(fitted.QueueBytes().value()) == 1);

		wide.VideoFrames(QueueLimit::Bounded(6));
		wide.Packets(QueueLimit::Bounded(5));
		TEST_REQUIRE(plan->Buffering(wide));
		const Ceiling bounded{plan, Producer::Decoder, plan->Tracks()[0]};
		TEST_REQUIRE(bounded.Frames() == 6);
		TEST_REQUIRE(bounded.Packets() == 5);
		const Ceiling boundedDemux{plan, Producer::Demuxer, plan->Tracks()[0]};
		TEST_REQUIRE(boundedDemux.Packets() == 5);
		return 0;
	}
}

int main(int argc, char** argv) {
	static constexpr std::array tests{
		TestEntry{"test_resource_budget_resolution_and_minima", test_resource_budget_resolution_and_minima},
		TestEntry{"test_packet_ceilings_do_not_query_memory", test_packet_ceilings_do_not_query_memory},
		TestEntry{"test_full_resources_keep_bounded_video_capacity", test_full_resources_keep_bounded_video_capacity},
		TestEntry{"test_buffering_policy_overrides_are_independent", test_buffering_policy_overrides_are_independent},
		TestEntry{"test_budget_scales_automatic_queues_both_ways", test_budget_scales_automatic_queues_both_ways},
	};
	return RunSelectedTest(argc, argv, tests);
}
