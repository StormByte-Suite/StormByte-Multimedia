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

#pragma once

#include <StormByte/size.hxx>
#include <StormByte/buffer/io/buffered_location_reader.hxx>
#include <StormByte/buffer/io/buffered_location_writer.hxx>
#include <StormByte/buffer/telemetry.hxx>
#include <StormByte/logger/log.hxx>
#include <StormByte/multimedia/codec.hxx>
#include <StormByte/multimedia/decode_policy.hxx>
#include <StormByte/multimedia/file.hxx>
#include <StormByte/multimedia/metadata/tag.hxx>
#include <StormByte/multimedia/pipeline/filters/ffmpeg.hxx>
#include <StormByte/multimedia/pipeline/filters/report.hxx>
#include <StormByte/multimedia/pipeline/plan.hxx>
#include <StormByte/multimedia/pipeline/progress.hxx>
#include <StormByte/multimedia/pipeline/resource_usage.hxx>
#include <StormByte/multimedia/pipeline/buffering.hxx>
#include <StormByte/multimedia/pipeline/telemetry.hxx>
#include <StormByte/multimedia/type.hxx>
#include <StormByte/multimedia/typedefs.hxx>
#include <StormByte/multimedia/visibility.h>
#include <StormByte/safe/clonable.hxx>
#include <StormByte/safe/function.hxx>
#include <StormByte/safe/map.hxx>
#include <StormByte/safe/optional.hxx>
#include <StormByte/safe/pair.hxx>
#include <StormByte/safe/string.hxx>
#include <StormByte/safe/vector.hxx>
#include <StormByte/type_traits.hxx>

#include <chrono>
#include <cstdint>
#include <string_view>
#include <utility>

/**
 * @namespace StormByte::Multimedia::Backend::Pipeline
 * @brief Multimedia-owned pipeline stages and unit holders.
 *
 * @ingroup multimedia_pipeline
 */
namespace StormByte::Multimedia::Backend::Pipeline {
	/**
	 * @class Transcoder
	 * @brief Coordinator behind @ref StormByte::Multimedia::Pipeline::Transcoder.
	 */
	class Transcoder;
}

/**
 * @namespace StormByte
 * @brief Root namespace of the StormByte suite.
 * @ingroup multimedia_pipeline
 */
namespace StormByte {
	/**
	 * @namespace StormByte::Multimedia
	 * @brief Audio and video processing types.
	 * @ingroup multimedia_pipeline
	 */
	namespace Multimedia {
		/**
		 * @namespace StormByte::Multimedia::Pipeline
		 * @brief Demux / decode / filter / encode / mux types.
		 * @ingroup multimedia_pipeline
		 */
		namespace Pipeline {
			/**
			 * @class Encoder
			 * @brief Encoder stage used to record settled track settings.
			 */
			class Encoder;

			/**
			 * @class Transcoder
			 * @brief Facade that maps tracks and runs one reader-to-writer job.
			 */
			class Transcoder;

			/**
			 * @enum ImplementationSide
			 * @brief Codec stage selected by a track implementation pin.
			 * @ingroup multimedia_pipeline
			 */
			enum class ImplementationSide {
				Decoder,		///< Source decoder implementation.
				Encoder			///< Destination encoder implementation.
			};

			/**
			 * @enum Status
			 * @brief Lifecycle of a Transcoder instance.
			 *
			 * The constructor leaves the job Stopped. Run starts the coordinator.
			 * OnStart may return Stopped / Error / Aborted to bail without
			 * starting the job. A second Run fails. Pause does not require a
			 * new instance. After Stop the job is spent.
			 *
			 * @ingroup multimedia_pipeline
			 */
			enum class Status {
				Stopped,		///< Constructed; Run has not started, or OnStart declined.
				Running,		///< Coordinator is alive and not paused.
				Paused,			///< Pause(); coordinator blocks until Resume or Cancel.
				Done,			///< Finished and flushed.
				Error,			///< A stage failed; Error() has text.
				Aborted			///< Cancel() while Running/Paused, or OnStart returned Aborted.
			};

			/**
			 * @class TrackSettled
			 * @brief What an encoder actually opened. Not intention.
			 *
			 * Plan / Track are the request. This type is filled after Encoder
			 * is open and passed to Transcoder::OnSettled. Derive it and return
			 * the type from Transcoder::EmptySettled to carry extra fields.
			 *
			 * @ingroup multimedia_pipeline
			 */
			class STORMBYTE_MULTIMEDIA_PUBLIC TrackSettled:
				public StormByte::Safe::Clonable<TrackSettled, StormByte::Safe::Unique<TrackSettled>> {
				public:
					/**
					 * @name Lifecycle
					 * @{
					 */

					/**
					 * @brief Empty settled row.
					 */
					TrackSettled();

					/**
					 * @brief Copy constructor.
					 * @param other Source row.
					 */
					TrackSettled(const TrackSettled& other);

					/**
					 * @brief Move constructor.
					 * @param other Row to take.
					 */
					TrackSettled(TrackSettled&& other);

					/**
					 * @brief Destructor.
					 */
					virtual ~TrackSettled() noexcept override;

					/**
					 * @brief Copy assignment.
					 * @param other Source row.
					 * @return *this.
					 */
					TrackSettled& operator=(const TrackSettled& other);

					/**
					 * @brief Move assignment.
					 * @param other Source row.
					 * @return *this.
					 */
					TrackSettled& operator=(TrackSettled&& other) noexcept;

					/**
					 * @}
					 */

					/**
					 * @brief Deep copy.
					 * @return Owning pointer to a new row of the same dynamic type.
					 * @note Derived rows must override in their provider module and use
					 *       Unique<TrackSettled>::MakePointer<Derived> for the exact payload.
					 */
					PointerType Clone() const override;

					/**
					 * @brief Move into a new pointer.
					 * @return Owning pointer to the moved row.
					 * @note Derived rows must override in their provider module to avoid slicing.
					 */
					PointerType Move() override;

					/**
					 * @brief Human-readable line for logs.
					 * @return One or more lines, no trailing newline required.
					 */
					virtual StormByte::Safe::String ToString() const;

					int In = -1;								///< Origin stream or attachment slot
					int Out = -1;								///< Index in Plan::Tracks after Add
					Type Kind = Type::Unknown;						///< Media kind
					const Codec* Source = nullptr;						///< Borrowed registry origin codec
					const Codec* Destination = nullptr;					///< Borrowed opened encoder codec, or null for remux
					StormByte::Safe::Optional<StormByte::Safe::String> Implementation;		///< Opened encoder implementation pin
					StormByte::Safe::Optional<double> Crf;					///< CRF/CQ actually used
					StormByte::Safe::Optional<std::int64_t> BitRate;				///< Bitrate actually used
					StormByte::Safe::Optional<std::int64_t> MaxBitRate;				///< VBV bitrate actually used
					StormByte::Safe::Optional<StormByte::Safe::String> Preset;			///< Preset actually used
					StormByte::Safe::Optional<StormByte::Safe::String> Tune;			///< Tune actually used
					StormByte::Safe::Map<StormByte::Safe::String, StormByte::Safe::String> FineTune;	///< Vendor options actually used
					StormByte::Safe::Optional<int> SampleFormat;				///< Encoder AVSampleFormat
					StormByte::Safe::Optional<int> SourceChannels;				///< Decoded channel count
					StormByte::Safe::Optional<int> EncoderChannels;				///< Encoder channel count
					StormByte::Safe::Optional<int> FrameSize;					///< Encoder frame size
					StormByte::Safe::Optional<int> SampleRate;					///< Samples per second
			};

			/**
			 * @class Transcoder
			 * @brief Facade that maps tracks and runs one reader-to-writer job.
			 *
			 * Connects operator>> and Filters for you. The stock class is a
			 * complete job: own reader/writer locations, choose origin streams,
			 * remux or encode each one, write through the Plan writer. You do
			 * not have to derive anything to transcode.
			 *
			 * Four input/output combinations are accepted: path/path, path/writer,
			 * reader/path, and reader/writer. Path arguments create local
			 * file locations; supplied location owners preserve their dynamic type.
			 * The job takes ownership of the reader and writer. Source analysis
			 * supplies stream information, attachments and metadata for the Plan.
			 *
			 * It is also the extension point. Mix what you need:
			 *
			 * - Hooks only. Keep the stock Plan and override OnConfigure,
			 *   OnStart, OnPlan, OnSettled, OnMeasureDone, OnAnalyticsDone,
			 *   OnProgress, OnDone, OnError, OnAborted.
			 * - A richer intention. Override EmptyPlan and return a type
			 *   derived from Plan. Plan::Check is virtual on that type.
			 * - A richer settled row. Override EmptySettled and return a
			 *   type derived from TrackSettled.
			 * - Logging. Override @ref InstallLog so this job's own lines
			 *   use another component path. Tube stages keep the Multimedia
			 *   defaults.
			 *
			 * EmptyPlan / EmptySettled only pick the dynamic type. This class
			 * still fills tracks from the fluent map and settled fields from
			 * the opened Encoder. One instance is one Run. Another job is
			 * another instance.
			 *
			 * Assembly uses the same connections as a manual pipeline. Filters
			 * close before the shared Plan is sent to Demuxer, then the Plan
			 * enters Running. Finished is published only after every stage and
			 * analytics complete. Failures and cancellation publish Failed.
			 *
			 * Mux order is the order of Video / Audio / Subtitle / Attachments
			 * calls. There is no output-index argument and no Destination
			 * setter: the container is the writer extension.
			 *
			 * Analytics attach with @ref Filter. After the job reaches
			 * Status::Done, @ref Reports returns the same snapshots a hand
			 * tube reads with @ref Filter::Analytics::Report on the leaf
			 * pointer.
			 *
			 * @ref Progress provides shared job progress. The handle remains usable
			 * after the job has been destroyed.
			 *
			 * Each constructor calls @ref InstallLog after the most-derived
			 * constructor body of this class. A derived constructor that
			 * constructs a subclass must call @ref InstallLog itself after
			 * that constructor.
			 *
			 * @ingroup multimedia_pipeline
			 */
			class STORMBYTE_MULTIMEDIA_PUBLIC Transcoder {
				public:
					/**
					 * @class Track
					 * @brief Fluent handle for one origin stream in this job.
					 *
					 * Writes the matching Config leaf. Mux order is the order
					 * of Add on this job, not a field here. Call before Run.
					 *
					 * @ingroup multimedia_pipeline
					 */
					class STORMBYTE_MULTIMEDIA_PUBLIC Track {
						public:
							/**
							 * @name Lifecycle
							 * @{
							 */

							/**
							 * @brief Copy constructor.
							 * @param other Source handle.
							 */
							Track(const Track& other) noexcept = default;

							/**
							 * @brief Move constructor.
							 * @param other Handle to take.
							 */
							Track(Track&& other) noexcept = default;

							/**
							 * @brief Destructor.
							 */
							~Track() noexcept = default;

							/**
							 * @brief Copy assignment.
							 * @param other Source handle.
							 * @return *this.
							 */
							Track& operator=(const Track& other) noexcept = default;

							/**
							 * @brief Move assignment.
							 * @param other Handle to take.
							 * @return *this.
							 */
							Track& operator=(Track&& other) noexcept = default;

							/**
							 * @}
							 */

							/**
							 * @brief Remux this track (no destination codec).
							 * @return *this.
							 */
							Track& Remux() noexcept;

							/**
							 * @brief Encodes this track to @p codec.
							 * @param codec Destination registry codec.
							 * @return *this.
							 */
							Track& Codec(const Codec& codec) noexcept;

							/**
							 * @brief Pins an FFmpeg encoder name.
							 * @param name Table name.
							 * @return *this.
							 */
							Track& Implementation(StormByte::Safe::String name);

							/**
							 * @brief Pins an FFmpeg implementation for either side of an encoded track.
							 * @param side Source decoder or destination encoder.
							 * @param name Implementation name; empty selects the default.
							 * @return *this.
							 */
							Track& Implementation(ImplementationSide side, StormByte::Safe::String name);

							/**
							 * @brief Selects hardware or software decoding for this video track.
							 * @param acceleration Decoder acceleration policy.
							 * @return *this.
							 */
							Track& Acceleration(DecodeAcceleration acceleration);

							/**
							 * @brief Sets CRF/CQ. Clears BitRate.
							 * @param value Quality value.
							 * @return *this.
							 */
							Track& CRF(double value);

							/**
							 * @brief Sets target bitrate. Clears CRF.
							 * @param bits_per_second Bits per second.
							 * @return *this.
							 */
							Track& BitRate(std::int64_t bits_per_second);

							/**
							 * @brief Sets VBV / max bitrate.
							 * @param bits_per_second Bits per second.
							 * @return *this.
							 */
							Track& MaxBitRate(std::int64_t bits_per_second);

							/**
							 * @brief Sets encoder preset.
							 * @param name Preset name.
							 * @return *this.
							 */
							Track& Preset(StormByte::Safe::String name);

							/**
							 * @brief Sets encoder tune.
							 * @param name Tune name.
							 * @return *this.
							 */
							Track& Tune(StormByte::Safe::String name);

							/**
							 * @brief Replaces vendor leftovers.
							 *
							 * Pass individual keys. For encoders with a packed private
							 * option (EncoderSetting::Params, e.g. x265-params), keys are
							 * packed into it; passing the packed option itself fails.
							 * Unknown keys fail the job when the encoder opens.
							 * @param options Key / value map.
							 * @return *this.
							 */
							Track& FineTune(StormByte::Safe::Map<StormByte::Safe::String, StormByte::Safe::String> options);

							/**
							 * @brief Overrides stream language.
							 * @param language ISO tag. Empty clears the override and keeps the source tag.
							 * @return *this.
							 */
							Track& Language(StormByte::Safe::String language);

							/**
							 * @brief Writes this track without a language tag.
							 * Containers whose language field is mandatory store their undefined value.
							 * @return *this.
							 */
							Track& RemoveLanguage();

							/**
							 * @brief Overrides stream title.
							 * @param title Title text. Empty clears the override and keeps the source title.
							 * @return *this.
							 */
							Track& Title(StormByte::Safe::String title);

							/**
							 * @brief Writes this track without a title.
							 * @return *this.
							 */
							Track& RemoveTitle();

							/**
							 * @brief Appends a Process, Packet or Analytics filter to this track.
							 * @tparam FilterType Child of Filter::Process, Filter::Packet
							 *         or Filter::Analytics.
							 * @tparam Args Filter constructor argument types.
							 * @param args Constructor arguments, forwarded.
							 * @return *this.
							 *
							 * Call before Transcoder::Run. Frame filters on a remux
							 * track Fail the stretch. Global analytics attach on
							 * Transcoder::Filter. Both are allowed; there is no dedup.
							 */
							template<typename FilterType, typename... Args>
							Track& Filter(Args&&... args) {
								m_owner->AttachFilter(m_slot,
									StormByte::Safe::Shared<Filter::FFmpeg>::MakePointer<FilterType>(std::forward<Args>(args)...));
								return *this;
							}

						private:
							/**
							 * @brief Parent job that constructs mapped track handles.
							 */
							friend class Transcoder;

							/**
							 * @brief Binds this handle to a mapped slot.
							 * @param owner Parent job.
							 * @param slot Index into the job map.
							 */
							Track(Transcoder& owner, StormByte::Size slot) noexcept;

							Transcoder* m_owner;	///< Borrowed parent job, which must outlive this handle
							StormByte::Size m_slot;	///< Job map index
					};

					/**
					 * @name Lifecycle
					 * @{
					 */

					/**
					 * @brief Builds reader and writer from paths.
					 * @param source Input path.
					 * @param destination Output path.
					 * @param logger Shared log for the job and the tube.
					 * @param duration Authoritative nanoseconds; otherwise use the container estimate, scanning only if unavailable.
					 *
					 * Stores @p logger as-is. @ref InstallLog runs at the end
					 * of this constructor.
					 */
					Transcoder(const StormByte::Safe::String& source,
						const StormByte::Safe::String& destination,
						StormByte::Safe::Shared<StormByte::Logger::Log> logger,
						StormByte::Safe::Optional<std::int64_t> duration = {});

					/**
					 * @brief Builds a local reader and takes @p writer.
					 * @param source Input path.
					 * @param writer Owned output location (moved).
					 * @param logger Shared log for the job and the tube.
					 * @param duration Authoritative nanoseconds; otherwise use the container estimate, scanning only if unavailable.
					 */
					Transcoder(const StormByte::Safe::String& source,
						StormByte::Safe::Unique<StormByte::Buffer::IO::BufferedLocationWriter> writer,
						StormByte::Safe::Shared<StormByte::Logger::Log> logger,
						StormByte::Safe::Optional<std::int64_t> duration = {});

					/**
					 * @brief Takes @p reader and builds a local writer.
					 * @param reader Owned input location (moved).
					 * @param destination Output path.
					 * @param logger Shared log for the job and the tube.
					 * @param duration Authoritative nanoseconds; otherwise use the container estimate, scanning only if unavailable.
					 */
					Transcoder(StormByte::Safe::Unique<StormByte::Buffer::IO::BufferedLocationReader> reader,
						const StormByte::Safe::String& destination,
						StormByte::Safe::Shared<StormByte::Logger::Log> logger,
						StormByte::Safe::Optional<std::int64_t> duration = {});

					/**
					 * @brief Takes both location owners without slicing.
					 * @param reader Owned input location (moved).
					 * @param writer Owned output location (moved).
					 * @param logger Shared log for the job and the tube.
					 * @param duration Authoritative nanoseconds; otherwise use the container estimate, scanning only if unavailable.
					 */
					Transcoder(StormByte::Safe::Unique<StormByte::Buffer::IO::BufferedLocationReader> reader,
						StormByte::Safe::Unique<StormByte::Buffer::IO::BufferedLocationWriter> writer,
						StormByte::Safe::Shared<StormByte::Logger::Log> logger,
						StormByte::Safe::Optional<std::int64_t> duration = {});

					/**
					 * @brief Builds local locations with an authoritative borrowed container.
					 * @param source Input path.
					 * @param destination Output path; its suffix does not select the muxer.
					 * @param container Registered identity, borrowed through job and Plan destruction.
					 * @param logger Shared application log.
					 * @param duration Authoritative nanoseconds; otherwise use the container estimate, scanning only if unavailable.
					 */
					Transcoder(const StormByte::Safe::String& source,
						const StormByte::Safe::String& destination,
						const class Container& container,
						StormByte::Safe::Shared<StormByte::Logger::Log> logger,
						StormByte::Safe::Optional<std::int64_t> duration = {});

					/**
					 * @brief Builds a local reader and takes the writer with an explicit container.
					 * @param source Input path.
					 * @param writer Owned output location.
					 * @param container Registered identity, borrowed through job and Plan destruction.
					 * @param logger Shared application log.
					 * @param duration Authoritative nanoseconds; otherwise use the container estimate, scanning only if unavailable.
					 */
					Transcoder(const StormByte::Safe::String& source,
						StormByte::Safe::Unique<StormByte::Buffer::IO::BufferedLocationWriter> writer,
						const class Container& container,
						StormByte::Safe::Shared<StormByte::Logger::Log> logger,
						StormByte::Safe::Optional<std::int64_t> duration = {});

					/**
					 * @brief Takes the reader and builds a writer with an explicit container.
					 * @param reader Owned input location.
					 * @param destination Output path; its suffix does not select the muxer.
					 * @param container Registered identity, borrowed through job and Plan destruction.
					 * @param logger Shared application log.
					 * @param duration Authoritative nanoseconds; otherwise use the container estimate, scanning only if unavailable.
					 */
					Transcoder(StormByte::Safe::Unique<StormByte::Buffer::IO::BufferedLocationReader> reader,
						const StormByte::Safe::String& destination,
						const class Container& container,
						StormByte::Safe::Shared<StormByte::Logger::Log> logger,
						StormByte::Safe::Optional<std::int64_t> duration = {});

					/**
					 * @brief Takes both locations with an authoritative borrowed container.
					 * @param reader Owned input location.
					 * @param writer Owned output location.
					 * @param container Registered identity; its registry must outlive the job and Plan.
					 * @param logger Shared application log.
					 * @param duration Authoritative nanoseconds; otherwise use the container estimate, scanning only if unavailable.
					 */
					Transcoder(StormByte::Safe::Unique<StormByte::Buffer::IO::BufferedLocationReader> reader,
						StormByte::Safe::Unique<StormByte::Buffer::IO::BufferedLocationWriter> writer,
						const class Container& container,
						StormByte::Safe::Shared<StormByte::Logger::Log> logger,
						StormByte::Safe::Optional<std::int64_t> duration = {});

					/**
					 * @brief Copy constructor.
					 * @param other Source job.
					 */
					Transcoder(const Transcoder& other) = delete;

					/**
					 * @brief Move constructor.
					 * @param other Job to take.
					 */
					Transcoder(Transcoder&& other) = delete;

					/**
					 * @brief Destructor. Stops the coordinator and joins.
					 */
					virtual ~Transcoder() noexcept;

					/**
					 * @brief Copy assignment.
					 * @param other Source job.
					 * @return *this.
					 */
					Transcoder& operator=(const Transcoder& other) = delete;

					/**
					 * @brief Move assignment.
					 * @param other Job to take.
					 * @return *this.
					 */
					Transcoder& operator=(Transcoder&& other) noexcept = delete;

					/**
					 * @}
					 */

					/**
					 * @brief Logger used by this job after @ref InstallLog.
					 * @return Job facade, or empty.
					 *
					 * Stock path is StormByte/Multimedia/Transcoder. Do not
					 * pass this pointer to a Step or filter; those use the
					 * application logger and the Multimedia stage path.
					 */
					const StormByte::Safe::Shared<StormByte::Logger::Log>& Logger() const noexcept;

					/**
					 * @brief Intention built for this job, if any.
					 * @return Plan, or empty before Run.
					 */
					inline const StormByte::Safe::Shared<class Plan>& Plan() const noexcept {
						return m_plan;
					}

					/**
					 * @name Map
					 * @{
					 */

					/**
					 * @brief Maps a video origin stream. Mux order is Add order.
					 * @note Each call adds an independent output, even for the same origin.
					 * @param in Origin stream index.
					 * @return Fluent handle.
					 */
					Track Video(int in) noexcept;

					/**
					 * @brief Maps an audio origin stream. Mux order is Add order.
					 * @note Each call adds an independent output, even for the same origin.
					 * @param in Origin stream index.
					 * @return Fluent handle.
					 */
					Track Audio(int in) noexcept;

					/**
					 * @brief Maps a subtitle origin stream. Mux order is Add order.
					 * @note Each call adds an independent output, even for the same origin.
					 * @param in Origin stream index.
					 * @return Fluent handle.
					 */
					Track Subtitle(int in) noexcept;

					/**
					 * @brief Keeps every source attachment.
					 * @return *this.
					 *
					 * Alias of Attachments with the star-star MIME pattern.
					 * Default is drop (do not call this).
					 */
					Transcoder& Attachments() noexcept;

					/**
					 * @brief Keeps source attachments whose MIME matches @p pattern.
					 * @param pattern Exact type/subtype, type-star category, or
					 *        star-star (all). Same matcher as Plan::Check.
					 * @return *this.
					 */
					Transcoder& Attachments(std::string_view pattern) noexcept;

					/**
					 * @brief Replaces a file-level tag in the output.
					 * Tags without an edit are copied from the source. Track and Disc
					 * are written verbatim, so "3" and "3/12" both work. Formats that
					 * cannot store @p tag ignore it; see Container::Stores.
					 * @param tag File tag.
					 * @param value New value. Empty drops the edit and keeps the source value.
					 * @return *this.
					 */
					Transcoder& Tag(StormByte::Multimedia::Metadata::FileTag tag, StormByte::Safe::String value) noexcept;

					/**
					 * @brief Writes the output without file tag @p tag.
					 * @param tag File tag.
					 * @return *this.
					 */
					Transcoder& RemoveTag(StormByte::Multimedia::Metadata::FileTag tag) noexcept;

					/**
					 * @brief Resource policy selected for this job.
					 * @return Policy, defaulting to @ref ResourceUsage::Full.
					 */
					ResourceUsage Resources() const noexcept;

					/**
					 * @brief Selects a resource policy before @ref Run.
					 * @param usage Full uses every logical processor for each software
					 *        video encoder. Medium uses 60 percent and Low 40
					 *        percent, truncated, at least one. Picture height
					 *        does not reduce that count. libx265 receives it as its
					 *        worker pool, up to 15 frame encoders and up to 8
					 *        lookahead threads, or one when the pool has fewer
					 *        than eight. From 1080p up it also enables
					 *        parallel motion estimation and mode analysis.
					 *        Software video decoders use frame threads capped
					 *        at 8.
					 *
					 * Full gives every software video encoder the whole
					 * logical-processor count. For libx265 that count is the
					 * pool. FFmpeg copies `threads` into the frame-encoder
					 * count, and one 4K wavefront cannot fill a 32-wide pool,
					 * so the frame encoders are capped at 15 while the pool
					 * keeps the budget. Lookahead takes up to 8 threads so it
					 * does not stall those encoders. Decoders stay at 8 frame
					 * threads: they only have to stay ahead of the encoder,
					 * and a 4K HEVC picture returns ENOMEM above 16.
					 * Hardware, audio and codecs without frame or slice threads
					 * stay at one CPU thread. Raw-video queues keep their existing
					 * profile, and VMAF still reduces its extractor pool in Medium
					 * and Low.
					 * Encoder options are applied only when supported.
					 * In reduced modes, raw-video queues share a RAM-aware reservation with
					 * conservative frame sizing and a two-frame floor, and VMAF workers
					 * are additionally bounded by resolution and available RAM.
					 * Explicit FineTune values that control threading conflict with Medium
					 * or Low and fail the job rather than bypassing the selected policy.
					 * This is not a hard CPU or RSS limit; codec libraries, filters and
					 * drivers may use additional resources.
					 */
					void Resources(ResourceUsage usage) noexcept;

					/**
					 * @brief CPU share reserved for this job.
					 * @return Threads, or zero when unset.
					 */
					unsigned ThreadBudget() const noexcept;

					/**
					 * @brief Limits this job to @p threads logical processors.
					 * @param threads Share for the whole job. Zero keeps the profile default.
					 *
					 * Must be set before @ref Run. Zero keeps the profile: every logical
					 * processor, 60 percent, or 40 percent. A positive value is
					 * that many cores for this one item, not divided by height.
					 * Each software video encoder receives it through its own
					 * option (x265 pool plus at most 15 frame encoders, VP9 row
					 * workers, SVT-AV1 level, Kvazaar threads). Software video
					 * decoders use frame threads capped at 8. Hardware, audio,
					 * subtitles and codecs without a threaded implementation
					 * stay at one CPU thread. This is not a hard OS affinity.
					 */
					void ThreadBudget(unsigned threads) noexcept;

					/**
					 * @brief Queue capacity overrides used by the Plan built on Run.
					 * @return Configured queue policy.
					 */
					BufferingPolicy Buffering() const noexcept;

					/**
					 * @brief Configure queue element caps before @ref Run.
					 * @param policy Automatic, bounded, or unlimited caps.
					 *
					 * Invalid minima fail the Transcoder. This policy does not alter
					 * CPU threading selected by @ref Resources.
					 */
					void Buffering(const BufferingPolicy& policy) noexcept;

					/**
					 * @brief Drops an origin stream (omit from the Plan).
					 * @param in Origin stream index.
					 * @return *this.
					 */
					Transcoder& Ignore(int in) noexcept;

					/**
					 * @brief Appends a global analytics filter. One node, every matching stretch.
					 * @tparam FilterType Child of Filter::Analytics.
					 * @tparam Args Filter constructor argument types.
					 * @param args Constructor arguments, forwarded.
					 * @return *this.
					 *
					 * Track-scoped analytics attach on Track::Filter. Both
					 * are allowed; there is no dedup.
					 */
					template<typename FilterType, typename... Args>
					Transcoder& Filter(Args&&... args) {
						static_assert(StormByte::Type::DerivedFrom<FilterType, Filter::Analytics>,
							"Track filters attach on Track::Filter");
						AttachAnalytics(StormByte::Safe::Shared<Filter::FFmpeg>::MakePointer<FilterType>(std::forward<Args>(args)...));
						return *this;
					}

					/**
					 * @}
					 */

					/**
					 * @name Run
					 * @{
					 */

					/**
					 * @brief Builds the Plan, starts the coordinator and returns.
					 *
					 * A second Run fails. Calls OnConfigure, EmptyPlan (moves the
					 * BufferedFile leaves), fills tracks from the fluent map,
					 * OnPlan, OnStart, then plan >> demuxer >> muxer. Does not
					 * block until Done.
					 */
					void Run() noexcept;

					/**
					 * @brief Requests abort. Coordinator ends in Status::Aborted unless a genuine failure occurs.
					 * @note Cancellation wakes paused stages and joins in-flight work before OnAborted.
					 */
					void Cancel() noexcept;

					/**
					 * @brief Pauses the job.
					 * Every stage (demux, decode, filters, encode, mux) blocks before its
					 * next work unit, so CPU use stops once in-flight units finish.
					 * Cancel still works while paused.
					 * Duration scans also wait at their next progress checkpoint.
					 */
					void Pause() noexcept;

					/**
					 * @brief Resumes after Pause.
					 */
					void Resume() noexcept;

					/**
					 * @brief Current lifecycle value.
					 * @return Status.
					 */
					enum Status Status() const noexcept;

					/**
					 * @brief Whether the job failed.
					 * @return true after Status::Error.
					 */
					bool Failed() const noexcept;

					/**
					 * @brief Failure text.
					 * @return Message, or empty.
					 */
					StormByte::Safe::Optional<StormByte::Safe::String> Error() const;

					/**
					 * @brief Shared telemetry for the original input reader.
					 * @return Shared handle. Retain it to inspect final I/O counters after this job dies.
					 */
					StormByte::Safe::Shared<StormByte::Buffer::ReadTelemetry> InputTelemetry() const noexcept;

					/**
					 * @brief Shared telemetry for the destination writer.
					 * @return Shared handle. Retain it to inspect final I/O counters after this job dies.
					 */
					StormByte::Safe::Shared<StormByte::Buffer::WriteTelemetry> OutputTelemetry() const noexcept;

					/**
					 * @brief Shared tube clock. Forwards Demuxer::Progress().
					 *
					 * Empty before Run wires the Demuxer. The user may keep
					 * the pointer after the job dies. No public setters.
					 *
					 * @return Const shared handle, or empty.
					 */
					StormByte::Safe::Shared<const class Progress> Progress() const noexcept;

					/**
					 * @brief Analytics snapshots after the job is Idle.
					 * @return Pair of flattened key (`vmaf[0]`, `vmaf[general]`,
					 *         `vmaf[0]#2` on an exact-key repeat) and
					 *         @ref Filter::Report.
					 *
					 * Track-scoped leaves use the origin index. Global Add
					 * uses `general`. Same contract as
					 * @ref Filters::Reports. Snapshots only; the leaves stay
					 * owned by the job. Meaningful after Status::Done.
					 * A low score is still Ok. Notice lines from a leaf
					 * are log, not this API.
					 */
					StormByte::Safe::Vector<StormByte::Safe::Pair<StormByte::Safe::String, Filter::Report>> Reports() const;

					/**
					 * @brief Shared job and stage telemetry, available before Run.
					 *
					 * Retain the handle to inspect final counters after the worker
					 * and its pipeline stages have been destroyed. Resident memory
					 * values are sampled process RSS and are not per-stage allocations.
					 *
					 * @return Shared telemetry handle, or empty without a backend.
					 */
					StormByte::Safe::Shared<const JobTelemetry> Telemetry() const noexcept;

					/**
					 * @brief true if not failed.
					 * @return Not Failed.
					 */
					explicit operator bool() const noexcept;

					/**
					 * @}
					 */

				protected:
					/**
					 * @brief Scopes this job's own logger.
					 *
					 * Stock path is StormByte/Multimedia/Transcoder with the
					 * Multimedia format and throttle. Override to use another
					 * path and other rules. Tube stages still use
					 * the @c StormByte/Multimedia/ prefix followed by the stage name.
					 * Do not call from a
					 * constructor. Each stock constructor calls this after
					 * the most-derived constructor of this class.
					 */
					virtual void InstallLog();

					/**
					 * @brief Application logger passed to the constructor.
					 * @return Logger given to the constructor, not the job facade.
					 *
					 * Hand this to a Step or filter. Those apply the Multimedia
					 * stage path themselves.
					 */
					inline const StormByte::Safe::Shared<StormByte::Logger::Log>& ApplicationLog() const noexcept {
						return m_app_log;
					}

					/**
					 * @brief Allocates the Plan type for this job.
					 * @param reader Owned origin location, transferred from this Transcoder.
					 * @param writer Owned destination location, transferred from this Transcoder.
					 * @param duration Authoritative nanoseconds; otherwise use the container estimate, scanning only if unavailable.
					 * @param container Borrowed authoritative registry identity; null guesses from the writer path.
					 * @return Plan of the desired dynamic type, with no tracks yet.
					 *
					 * Override to return a type derived from Plan. Tracks are
					 * filled from the fluent map after this returns. After the
					 * call this Transcoder no longer owns the leaves.
					 * Allocation failures propagate to the coordinator, which fails the job.
					 * Construct Shared<Plan>::MakePointer<Derived> in the provider module
					 * so the exact payload is released there. Keep a local DurationProgress()
					 * observer and pass its address to the observing Plan constructor.
					 */
					virtual StormByte::Safe::Shared<class Plan> EmptyPlan(
						StormByte::Safe::Unique<StormByte::Buffer::IO::BufferedLocationReader> reader,
						StormByte::Safe::Unique<StormByte::Buffer::IO::BufferedLocationWriter> writer,
						StormByte::Safe::Optional<std::int64_t> duration = {},
						const class Container* container = nullptr) const;

					/**
					 * @brief Observer for duration resolution in custom EmptyPlan implementations.
					 * @return Provider-owned observer to borrow during Plan construction.
					 * @note The callback borrows this job; it must not outlive the Transcoder.
					 * It waits while paused and returns Failure on cancellation, causing
					 * File::Duration to stop scanning and rewind its reader.
					 */
					StormByte::Safe::Function<void(double)> DurationProgress() const;

					/**
					 * @brief Allocates the settled-row type.
					 * @return Empty row of the desired dynamic type.
					 *
					 * Override to return a type derived from TrackSettled.
					 * MarkSettled fills it and calls OnSettled. Construct
					 * Unique<TrackSettled>::MakePointer<Derived> in the provider module.
					 */
					virtual StormByte::Safe::Unique<TrackSettled> EmptySettled() const;

					/**
					 * @brief Last chance to raise ceilings before the job starts.
					 */
					virtual void OnConfigure() noexcept;

					/**
					 * @brief Gate after the Plan is filled.
					 * @return Running to proceed, Error / Aborted / Stopped to bail.
					 */
					virtual enum Status OnStart() noexcept;

					/**
					 * @brief Intention, just before plan >> demuxer.
					 * @param plan Filled Plan (still owned by this job).
					 */
					virtual void OnPlan(const class Plan& plan) noexcept;

					/**
					 * @brief One encode lane finished Encoder open.
					 * @param track Settled row from EmptySettled.
					 */
					virtual void OnSettled(const TrackSettled& track) noexcept;

					/**
					 * @brief Measure pass closed.
					 *
					 * Not called if this tube did not mount a measure pass.
					 */
					virtual void OnMeasureDone() noexcept;

					/**
					 * @brief Analytics taps idle.
					 *
					 * Not called if this tube did not mount analytics.
					 */
					virtual void OnAnalyticsDone() noexcept;

					/**
					 * @brief Progress tick. Read @ref Progress.
					 */
					virtual void OnProgress() noexcept;

					/**
					 * @brief Successful flush.
					 */
					virtual void OnDone() noexcept;

					/**
					 * @brief Hard error.
					 * @param message Error text, possibly empty when allocation failed.
					 */
					virtual void OnError(const StormByte::Safe::String& message) noexcept;

					/**
					 * @brief Cancel completed.
					 */
					virtual void OnAborted() noexcept;

				private:
					/**
					 * @brief Backend coordinator that runs this job's pipeline.
					 */
					friend class Backend::Pipeline::Transcoder;

					/**
					 * @brief Fluent handle that configures this job's mapped tracks.
					 */
					friend class Track;

					/**
					 * @brief Common constructor retaining an optional borrowed destination identity.
					 * @param reader Owned input location.
					 * @param writer Owned output location.
					 * @param logger Shared application log.
					 * @param duration Authoritative source nanoseconds.
					 * @param container Borrowed registry identity, or null for automatic selection.
					 */
					Transcoder(StormByte::Safe::Unique<StormByte::Buffer::IO::BufferedLocationReader> reader,
						StormByte::Safe::Unique<StormByte::Buffer::IO::BufferedLocationWriter> writer,
						StormByte::Safe::Shared<StormByte::Logger::Log> logger,
						StormByte::Safe::Optional<std::int64_t> duration,
						const class Container* container);

					/**
					 * @brief Marks a hard error and cancels the coordinator.
					 * @param reason Message stored in Error().
					 */
					void Fail(std::string_view reason) noexcept;

					/**
					 * @brief Marks failure without storing a message or allocating.
					 */
					void Fail() noexcept;

					/**
					 * @brief Opens a consultation File from the reader path and discards it after use.
					 * @return false if owner.Fail() was called.
					 */
					bool ProbeSource() noexcept;

					/**
					 * @brief Maps one origin stream. Mux slot is the next Add.
					 * @param in Origin index.
					 * @param kind Expected type.
					 * @return Fluent track handle.
					 */
					Track AddTrack(int in, Type kind) noexcept;

					/**
					 * @brief Records encoder open into a TrackSettled and fires OnSettled.
					 * @param out Mapped output slot of the lane.
					 * @param encoder Encoder that just opened.
					 */
					void MarkSettled(int out, Encoder& encoder);

					/**
					 * @brief Whether @p slot is a mapped track.
					 * @param slot Job map index.
					 * @return true if the slot exists.
					 */
					bool ValidSlot(StormByte::Size slot) const noexcept;

					/**
					 * @brief Appends a track filter (Process, Packet or Analytics) to @p slot.
					 * @param slot Job map index.
					 * @param filter Filter instance.
					 */
					void AttachFilter(StormByte::Size slot, StormByte::Safe::Shared<Filter::FFmpeg> filter);

					/**
					 * @brief Appends a global analytics filter (one node).
					 * @param filter Filter instance.
					 */
					void AttachAnalytics(StormByte::Safe::Shared<Filter::FFmpeg> filter);

					StormByte::Safe::Shared<StormByte::Logger::Log> m_app_log;					///< Application logger used by pipeline stages
					StormByte::Safe::Shared<StormByte::Logger::Log> m_logger;					///< Job logger after InstallLog
					StormByte::Safe::Shared<StormByte::Buffer::ReadTelemetry> m_input_telemetry;			///< Input counters retained across owner transfer
					StormByte::Safe::Shared<StormByte::Buffer::WriteTelemetry> m_output_telemetry;		///< Output counters retained across owner transfer
					StormByte::Safe::Unique<StormByte::Buffer::IO::BufferedLocationReader> m_reader;		///< Origin owner until EmptyPlan consumes it
					StormByte::Safe::Unique<StormByte::Buffer::IO::BufferedLocationWriter> m_writer;		///< Destination owner until EmptyPlan consumes it
					StormByte::Safe::Optional<std::int64_t> m_duration;						///< Authoritative source nanoseconds, when supplied
					const class Container* m_container = nullptr;						///< Borrowed registry identity; registry outlives the job and retained Plan.
					StormByte::Safe::Unique<File> m_consult;								///< Provider-owned consultation snapshot discarded after analysis
					StormByte::Safe::Shared<class Plan> m_plan;								///< Intention shared with the pipeline after Run
					StormByte::Safe::Unique<Backend::Pipeline::Transcoder> m_backend;				///< Provider-owned coordinator constructed and destroyed out of line
					bool m_armed;										///< Whether EmptyPlan has already consumed the location owners
			};
		}
	}
}

/**
 * @brief Registers the complete provider-owned settled row.
 * @note Derived clone and move implementations must retain creator-module lifecycle.
 */
STORMBYTE_DECLARE_MAYBE_SAFE(StormByte::Multimedia::Pipeline::TrackSettled);

/**
 * @brief Registers the borrowing fluent track handle.
 * @note The parent Transcoder must outlive the handle.
 */
STORMBYTE_DECLARE_MAYBE_SAFE(StormByte::Multimedia::Pipeline::Transcoder::Track);

/**
 * @brief Registers the inheritable facade with out-of-line provider lifecycle.
 * @note Providers, Base and Logger must remain loaded with compatible C++ ABIs.
 */
STORMBYTE_DECLARE_MAYBE_SAFE(StormByte::Multimedia::Pipeline::Transcoder);
