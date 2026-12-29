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
#include <StormByte/multimedia/backend/pipeline/host.hxx>
#include <StormByte/multimedia/backend/pipeline/pipe.hxx>
#include <StormByte/multimedia/backend/pipeline/pumper.hxx>
#include <StormByte/multimedia/backend/pipeline/worker.hxx>
#include <StormByte/multimedia/log.hxx>
#include <StormByte/multimedia/pipeline/plan.hxx>
#include <StormByte/multimedia/pipeline/step.hxx>
#include <StormByte/multimedia/pipeline/track.hxx>
#include <StormByte/multimedia/type.hxx>
#include <StormByte/safe/pointers.hxx>
#include <StormByte/safe/unique_lock.hxx>
#include <StormByte/safe/string.hxx>

#include <chrono>
#include <algorithm>
#include <limits>
#include <memory>
#include <new>
#include <string>
#include <utility>
#include <vector>

using namespace StormByte::Multimedia::Pipeline;
namespace Backend = StormByte::Multimedia::Backend;
using StormByte::Logger::Level;

namespace {
	class MountedWorker final: public Backend::Pipeline::Worker {
		public:
			MountedWorker(Backend::Pipeline::Host& host,
				StormByte::Safe::Unique<Backend::Pipeline::Worker> worker) noexcept
			: Backend::Pipeline::Worker(host), m_worker(std::move(worker)) {}

			void Setup() noexcept override {
				m_worker->Setup();
			}

			void Process(Item::PointerType item) noexcept override {
				m_worker->Process(std::move(item));
			}

			void Halt() noexcept override {
				m_worker->Halt();
			}

		protected:
			void Flush() noexcept override {}

		private:
			StormByte::Safe::Unique<Backend::Pipeline::Worker> m_worker;
	};
}

class Step::Surface final: public StormByte::Multimedia::Backend::Pipeline::Host {
	public:
		explicit Surface(Step& step) noexcept
		:	m_step(step) {}

		void Emit(Item::PointerType item) noexcept override {
			m_step.Emit(std::move(item));
		}

		void Wait() noexcept override {
			m_step.Wait();
		}

		bool Stopping() const noexcept override {
			return m_step.Stopping();
		}

		void WaitWhileHeld() noexcept override {
			if (const auto plan = m_step.Plan())
				plan->WaitWhileHeld(m_step);
		}

		void Fail(std::string_view reason) noexcept override {
			try {
				m_step.Fail(StormByte::Safe::String(reason));
			} catch (const StormByte::Safe::AllocationError&) {
				m_step.Fail();
			} catch (const std::bad_alloc&) {
				m_step.Fail();
			}
		}

		void Fail() noexcept override {
			m_step.Fail();
		}

		void Log(StormByte::Logger::Level level, std::string_view message) noexcept override {
			m_step.Log(level, message);
		}

		void Ended() noexcept override {
			m_step.m_exhausted = true;
		}

		bool Exhausted() const noexcept override {
			return m_step.m_exhausted;
		}

		Item::PointerType Pull() noexcept override {
			Item::PointerType item;
			m_step.pipe() >> item;
			if (item)
				m_step.m_telemetry->RecordInput(item->Kind());
			return item;
		}

		bool InputEof() const noexcept override {
			return m_step.pipe().InputEof();
		}

		void CloseOutput() noexcept override {
			if (m_step.Failed()) {
				m_step.pipe().Abort();
				return;
			}
			m_step.pipe().Close(&m_step, [](void* owner, std::string_view message) noexcept {
				static_cast<Step*>(owner)->Log(Level::LowLevel, message);
			});
		}

		void Completed(bool success) noexcept override {
			if (m_step.m_name == Producer::Encoder)
				m_step.WakeDownstream();
			m_step.NotifyComplete(success);
		}

		void BecameReady() noexcept override {
			m_step.Log(Level::Debug, "ready");
			m_step.Wake();
			if (m_step.m_name == Producer::Encoder)
				m_step.WakeDownstream();
		}

		void RecordWork(std::chrono::nanoseconds duration) noexcept override {
			m_step.m_telemetry->RecordProcess(duration);
			m_step.RecordWork(std::chrono::duration_cast<std::chrono::microseconds>(duration).count());
		}

		StageTelemetry& Telemetry() noexcept override {
			return *m_step.m_telemetry;
		}

		void DumpWork() noexcept override {
			m_step.DumpWork();
		}

	private:
		Step& m_step;
};

class Step::PrivateState {
	public:
		explicit PrivateState(Step& owner)
		:	surface(owner) {
			pipe.FailureHandler(&owner, [](void* context, StormByte::Buffer::QueueStatus status) noexcept {
				auto& step = *static_cast<Step*>(context);
				if (status == StormByte::Buffer::QueueStatus::Closed) {
					const auto plan = step.Plan();
					if (step.Stopping() || (plan && plan->State() == Plan::State::Failed))
						return;
				}
				step.Fail(Backend::Pipeline::QueueFailureReason(status));
			});
		}

		Backend::Pipeline::Pipe pipe;							///< Input/output queues and wait synchronization
		Surface surface;										///< Host adapter borrowing the owning step
		StormByte::Safe::Unique<Backend::Pipeline::Pumper> pumper;	///< Worker driver owned through Base heap callbacks
		StormByte::Safe::Mutex mutex;							///< Plan identity and local failure synchronization
		std::vector<Step*> downstream;						///< Borrowed graph links; graph owners serialize assembly and teardown
		std::vector<Step*> upstream;						///< Stages that list this one downstream; unlinked on destruction
		std::vector<Step*> pendingWire;						///< Links waiting for a plan before track hoppers exist
};

Step::Step(StormByte::Safe::Shared<StormByte::Logger::Log> log,
	enum Producer name,
	Kinds receives, Kinds produces)
:	m_log(StormByte::Multimedia::UseLog(std::move(log), ToString(name))),
	m_name(name),
	m_receives(receives),
	m_produces(produces),
	m_state(nullptr),
	m_telemetry(StormByte::Safe::MakeShared<StageTelemetry>()),
	m_exhausted(false),
	m_workN(0),
	m_workMin(std::numeric_limits<std::int64_t>::max()),
	m_workMax(0),
	m_lastWork(0) {
	m_state = new PrivateState(*this);
	Log(Level::Notice, "created");
}

Step::~Step() noexcept {
	Halt();
	// Owners may release linked stages in any order; an upstream worker that is still
	// finishing must never reach this stage through a stale downstream pointer.
	std::vector<Step*> upstream;
	std::vector<Step*> downstream;
	{
		StormByte::Safe::UniqueLock lock(m_state->mutex);
		upstream.swap(m_state->upstream);
		downstream.swap(m_state->downstream);
	}
	for (auto* stage : upstream) {
		StormByte::Safe::UniqueLock lock(stage->m_state->mutex);
		std::erase(stage->m_state->downstream, this);
		std::erase(stage->m_state->pendingWire, this);
	}
	for (auto* stage : downstream) {
		StormByte::Safe::UniqueLock lock(stage->m_state->mutex);
		std::erase(stage->m_state->upstream, this);
	}
	if (const auto plan = Plan())
		plan->Unobserve(*this);
	delete m_state;
}

StormByte::Safe::Shared<class Plan> Step::Plan() const noexcept {
	StormByte::Safe::UniqueLock lock(m_state->mutex);
	return m_plan;
}

void Step::Plan(StormByte::Safe::Shared<class Plan> plan) noexcept try {
	if (!plan) {
		Fail("plan owner is empty");
		return;
	}
	std::vector<Step*> downstream;
	StormByte::Safe::Optional<StormByte::Safe::String> error;
	bool conflict = false;
	{
		StormByte::Safe::UniqueLock lock(m_state->mutex);
		if (m_plan == plan)
			return;
		conflict = static_cast<bool>(m_plan);
		if (!conflict) {
			m_plan = plan;
			error = m_error;
			downstream = m_state->downstream;
		}
	}
	if (conflict) {
		plan->State(Plan::State::Failed, StormByte::Safe::String{"connected stages have conflicting plans"});
		Fail("connected stages have conflicting plans");
		return;
	}
	m_state->pipe.Buffering(
		Backend::Pipeline::Ceiling::AdmitOneItem(*plan, plan->Buffering()), InputCeiling());
	plan->Observe(*this);
	if (error)
		plan->State(Plan::State::Failed, error);
	for (auto* stage : downstream)
		stage->Plan(plan);
	std::vector<Step*> pending;
	{
		StormByte::Safe::UniqueLock lock(m_state->mutex);
		pending.swap(m_state->pendingWire);
	}
	for (auto* stage : pending)
		if (stage)
			Wire(*stage);
	if (m_name == Producer::Demuxer)
		plan->State(Plan::State::Running);
	Wake();
} catch (const StormByte::Safe::AllocationError&) {
	Fail();
} catch (const std::bad_alloc&) {
	Fail();
}

void Step::Wire(Step& downstream) noexcept try {
	const auto plan = Plan() ? Plan() : downstream.Plan();
	if (!plan)
		return;
	for (const auto& track : plan->Tracks()) {
		if (!track || track->Type() == StormByte::Multimedia::Type::Attachment)
			continue;
		pipe().To(track->In()) >> downstream.pipe();
		downstream.pipe().Capacity(track->In(), downstream.InputCeiling());
	}
} catch (const StormByte::Safe::AllocationError&) {
	Fail();
} catch (const std::bad_alloc&) {
	Fail();
}

void Step::NotifyComplete(bool success) noexcept try {
	if (const auto plan = Plan())
		plan->Complete(*this, success);
} catch (const StormByte::Safe::AllocationError&) {
	Fail();
} catch (const std::bad_alloc&) {
	Fail();
}

bool Step::Connect(Step& downstream) noexcept try {
	bool linked = false;
	{
		StormByte::Safe::UniqueLock lock(m_state->mutex);
		auto& links = m_state->downstream;
		if (std::find(links.begin(), links.end(), &downstream) == links.end()) {
			links.push_back(&downstream);
			linked = true;
		}
	}
	if (linked) {
		try {
			StormByte::Safe::UniqueLock lock(downstream.m_state->mutex);
			downstream.m_state->upstream.push_back(this);
		} catch (...) {
			StormByte::Safe::UniqueLock lock(m_state->mutex);
			std::erase(m_state->downstream, &downstream);
			throw;
		}
	}
	const auto sourcePlan = Plan();
	const auto targetPlan = downstream.Plan();
	if (sourcePlan)
		downstream.Plan(sourcePlan);
	else if (targetPlan)
		Plan(targetPlan);
	return !Failed() && !downstream.Failed();
} catch (const StormByte::Safe::AllocationError&) {
	Fail();
	return false;
} catch (const std::bad_alloc&) {
	Fail();
	return false;
}

bool Step::WaitPlan() noexcept try {
	m_state->pipe.WaitWake(this, [](void* owner) noexcept {
		auto& step = *static_cast<Step*>(owner);
		const auto plan = step.Plan();
		return step.Stopping() || (plan && plan->State() != Plan::State::Created);
	});
	const auto plan = Plan();
	if (Stopping() || !plan)
		return false;
	if (plan->State() != Plan::State::Running) {
		Fail(plan->Error().value_or(StormByte::Safe::String{"plan is not running"}));
		return false;
	}
	return true;
} catch (const StormByte::Safe::AllocationError&) {
	Fail();
	return false;
} catch (const std::bad_alloc&) {
	Fail();
	return false;
}

State Step::Status() const noexcept {
	if (m_state->pumper)
		return m_state->pumper->Status();
	return m_telemetry->Status();
}

StormByte::Safe::Shared<const StageTelemetry> Step::Telemetry() const {
	const auto origin = Label();
	m_telemetry->SetOrigin(origin);
	return m_telemetry;
}

StormByte::Buffer::QueueSnapshot Step::QueueSnapshot(int track) const noexcept {
	return m_state->pipe.Snapshot(track);
}

void Step::CloseHoppers() noexcept {
	m_state->pipe.Abort();
}

void Step::Fail(StormByte::Safe::String reason) noexcept {
	try {
		StormByte::Safe::Shared<class Plan> plan;
		StormByte::Safe::String message;
		{
			StormByte::Safe::UniqueLock lock(m_state->mutex);
			if (!m_error)
				m_error = std::move(reason);
			message = *m_error;
			plan = m_plan;
		}
		m_telemetry->SetError(message);
		if (m_name == Producer::Encoder)
			WakeDownstream();
		if (plan)
			plan->State(Plan::State::Failed, message);
		Log(Level::Error, message);
		if (m_state->pumper)
			m_state->pumper->Fail();
		CloseHoppers();
		Wake();
	} catch (const StormByte::Safe::AllocationError&) {
		Fail();
	} catch (const std::bad_alloc&) {
		Fail();
	}
}

void Step::Fail(std::string_view reason) noexcept {
	try {
		Fail(StormByte::Safe::String{reason});
	} catch (const StormByte::Safe::AllocationError&) {
		Fail();
	} catch (const std::bad_alloc&) {
		Fail();
	}
}

void Step::Fail() noexcept {
	StormByte::Safe::Shared<class Plan> plan;
	{
		StormByte::Safe::UniqueLock lock(m_state->mutex);
		plan = m_plan;
	}
	m_telemetry->SetState(State::Failed);
	if (m_name == Producer::Encoder)
		WakeDownstream();
	if (plan)
		plan->State(Plan::State::Failed, {});
	if (m_state->pumper)
		m_state->pumper->Fail();
	CloseHoppers();
	Wake();
}

bool Step::Failed() const noexcept {
	return Status() == State::Failed;
}

bool Step::Ready() const noexcept {
	return Status() == State::Ready;
}

void Step::Stop() noexcept {
	const State state = Status();
	const bool signaled = state == State::Created || state == State::Ready;
	if (m_state->pumper)
		m_state->pumper->Stop();
	if (signaled)
		Log(Level::LowLevel, "stop");
	CloseHoppers();
	Wake();
}

StormByte::Size Step::InputCeiling() const noexcept {
	if (!m_plan || m_plan->Tracks().empty())
		return 0;
	const StormByte::Safe::Shared<const StormByte::Multimedia::Pipeline::Plan> plan = m_plan;
	const Backend::Pipeline::Ceiling cap{plan, m_name, plan->Tracks()[0]};
	if (Receives().Has(Kind::Frame) && cap.Frames() != 0)
		return cap.Frames();
	if (Receives().Has(Kind::Packet) && cap.Packets() != 0)
		return cap.Packets();
	return 0;
}

bool Step::Stopping() const noexcept {
	const State state = Status();
	if (state == State::Stopping || state == State::Stopped || state == State::Failed)
		return true;
	const auto plan = Plan();
	return plan && plan->State() == Plan::State::Aborted;
}

StormByte::Safe::Optional<StormByte::Safe::String> Step::Error() const {
	StormByte::Safe::UniqueLock lock(m_state->mutex);
	return m_error;
}

void Step::Wake() noexcept {
	m_state->pipe.Wake();
}

void Step::WakeDownstream() noexcept {
	// Held across the wakes so a downstream stage cannot finish unlinking and free itself mid-loop.
	StormByte::Safe::UniqueLock lock(m_state->mutex);
	for (auto* stage : m_state->downstream)
		stage->m_state->pipe.Wake();
}

Backend::Pipeline::Pipe& Step::pipe() noexcept {
	return m_state->pipe;
}

const Backend::Pipeline::Pipe& Step::pipe() const noexcept {
	return m_state->pipe;
}

void Step::Wait() noexcept {
	Log(Level::LowLevel, "wait");
	m_state->pipe.Wait(this, [](void* owner) noexcept {
		auto& step = *static_cast<Step*>(owner);
		return step.Stopping() || step.pipe().Ready() || step.pipe().InputEof() || step.WakeNow();
	}, [](void* owner, std::chrono::nanoseconds duration) noexcept {
		auto& step = *static_cast<Step*>(owner);
		step.m_telemetry->RecordWait(duration);
		step.Log(Level::LowLevel, "wake");
		step.AfterWait();
	});
}

bool Step::WakeNow() const noexcept {
	return false;
}

void Step::AfterWait() noexcept {}

void Step::Emit(Item::PointerType item) noexcept {
	if (item)
		m_telemetry->RecordOutput(item->Kind());
	item >> m_state->pipe;
}

Item::PointerType Step::CloneItem(const Item& item) const {
	return item.Clone();
}

StormByte::Safe::String Step::Label() const {
	return StormByte::Safe::String(ToString(m_name));
}

void Step::Log(StormByte::Logger::Level level, std::string_view message) noexcept try {
	if (!m_log)
		return;
	*m_log << level << message << std::endl;
} catch (const StormByte::Safe::AllocationError&) {
	Fail();
} catch (const std::bad_alloc&) {
	Fail();
}

void Step::RecordWork(std::int64_t microseconds) noexcept {
	if (microseconds < 0)
		microseconds = 0;
	++m_workN;
	m_lastWork = microseconds;
	if (microseconds < m_workMin)
		m_workMin = microseconds;
	if (microseconds > m_workMax)
		m_workMax = microseconds;
}

std::int64_t Step::LastWork() const noexcept {
	return m_lastWork;
}

void Step::DumpWork() noexcept try {
	if (m_workN == 0)
		return;
	Log(Level::Debug, StormByte::Safe::String::ReplaceToken("work n={} min={}us max={}us",
		m_workN, m_workMin, m_workMax));
	m_workN = 0;
	m_workMin = std::numeric_limits<std::int64_t>::max();
	m_workMax = 0;
	m_lastWork = 0;
} catch (const StormByte::Safe::AllocationError&) {
	Fail();
} catch (const std::bad_alloc&) {
	Fail();
}

Backend::Pipeline::Host& Step::Face() noexcept {
	return m_state->surface;
}

void Step::Mount(StormByte::Safe::Unique<Backend::Pipeline::Pumper> pumper,
	StormByte::Safe::Unique<Backend::Pipeline::Worker> worker) {
	if (m_state->pumper || !pumper || !worker)
		return;
	m_state->pumper = std::move(pumper);
	m_state->pumper->Bind(StormByte::Safe::MakeUnique<MountedWorker>(Face(), std::move(worker)));
}

void Step::Launch() noexcept {
	if (!m_state->pumper || Stopping())
		return;
	Log(Level::LowLevel, "launch");
	m_state->pipe.Listen();
	m_state->pumper->Launch();
}

void Step::Halt() noexcept {
	Log(Level::LowLevel, "halt/join begin");
	Stop();
	if (m_state->pumper)
		m_state->pumper->Halt();
	Log(Level::LowLevel, "halt/join end");
}

Step& StormByte::Multimedia::Pipeline::operator>>(Step& from, Step& to) noexcept try {
	if (!from.Connect(to))
		return to;
	if (from.Plan() || to.Plan())
		from.Wire(to);
	else {
		StormByte::Safe::UniqueLock lock(from.m_state->mutex);
		from.m_state->pendingWire.push_back(&to);
	}
	from.Log(Level::Debug, "bound to " + std::string(ToString(to.m_name)));
	return to;
} catch (const StormByte::Safe::AllocationError&) {
	from.Fail(); to.Fail();
	return to;
} catch (const std::bad_alloc&) {
	from.Fail(); to.Fail();
	return to;
}
