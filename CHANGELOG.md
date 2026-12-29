# Changelog

All notable changes to this project are documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Summary]

StormByte Multimedia provides checked asynchronous media processing and real-time preview. Its fluent `Transcoder` API maps streams, remuxes or re-encodes them, applies typed filters and reports progress without requiring application code to call FFmpeg directly. When a workflow needs more control, the same pipeline stages can be connected manually. `SimplePlayer` handles preview decoding and timing through an application-supplied `Display`.

The C++26 API includes codec and container registries, `File` inspection, owned `Plan`s, pipeline stages, filters, analytics, progress and telemetry. Backend codec and format contexts remain private; filter-facing frame, packet and graph adapters are available when needed. Cross-module values and lifetimes use StormByte Base's `Safe` APIs and require compatible provider/consumer ABIs.

The module uses [StormByte Base](https://github.com/StormByte-Suite/StormByte/releases/tag/3.0.0), [StormByte Logger](https://github.com/StormByte-Suite/StormByte-Logger/releases/tag/3.0.0) and [StormByte System](https://github.com/StormByte-Suite/StormByte-System/releases/tag/3.0.0) at version 3.0.0, and [StormByte Buffer](https://github.com/StormByte-Suite/StormByte-Buffer/releases/tag/4.0.0) at version 4.0.0, plus FFmpeg, libvmaf, zimg, libebur128 and Tesseract/Leptonica with OCR language data. Dependencies may be bundled or selected from the system at build time; the resulting build determines which codecs and filters are available. This repository implements Multimedia only, not the other StormByte modules.

Original Multimedia sources are dual-licensed LGPL-3.0-or-later or commercial. Third-party dependencies and redistributed fixtures keep their own licenses; neither option grants codec patent rights. GPL/nonfree FFmpeg build options affect the resulting binary's redistribution requirements, not the license of the original Multimedia source.

- Module overview, build options and usage: [README.md](README.md)
- Original-source license: [LICENSE](LICENSE) and [COPYING.LGPLv3](COPYING.LGPLv3)
- Third-party notices and fixture provenance: [NOTICE](NOTICE) and [test/files/README.md](test/files/README.md)

## [Planned]

- Investigate FFmpeg's handling of packed DivX/MPEG-4 AVI with missing VOL
  control parameters and B-frame reordering. With FFmpeg 9.0.2, one affected
  sample produces a duplicate decoded reference, a roughly one-frame video
  timestamp shift and a non-increasing final timestamp warning. Multimedia
  currently follows FFmpeg's best-effort timestamps; the underlying issue
  remains. Compare container timing, coded VOP timing, frame identity, duration
  and A/V synchronization, including seeks and variable-frame-rate inputs.
  Do not assume either DTS order or the VOP clock always gives the original
  presentation times: some encoders can discard source timing information.
  Any upstream fix should preserve existing behavior when timing cannot be
  recovered reliably and avoid inventing timestamps or dropping valid frames.
- Design optional GPU color-conversion and HDR-to-SDR tone-mapping backends for Linux, Windows and macOS. Evaluate Vulkan/VA-API/CUDA interoperability on Linux, D3D11 video processing or shaders on Windows, and VideoToolbox/Metal on macOS; preserve correct PQ/HLG transfer, primaries, range and mastering metadata. Check backend availability and licensing/build implications before adding dependencies, retain an explicit CPU fallback and test output against the current color-managed reference.
- Explore bounded, explicitly owned GPU-frame delivery so native presentation can avoid hardware-frame download and RGB re-upload. Define device/context ownership, synchronization, frame lifetime, cancellation and cross-thread rules without exposing private FFmpeg types or breaking existing Display consumers.
- Coordinate native HDR presentation with consumers such as Alchemist: negotiate a genuinely HDR-capable output/swapchain and active OS/compositor/display support, propagate signal metadata and handle screen changes. Evaluate Vulkan/native color-management support on Linux, DXGI HDR10/scRGB on Windows and Metal/EDR on macOS. Do not equate an OpenGL surface or a 16-bit texture with HDR output; retain SDR tone mapping when HDR cannot be confirmed.
- Complete cross-platform validation for SDR/HDR output, actual hardware decoder selection, GPU processing, fallback behavior, A/V sync and CPU contention using the new diagnostics. Do not treat Auto decode policy alone as proof that hardware acceleration is active.

## [Unreleased]

### Changed

- The CPU profile is an explicit thread count, never FFmpeg's automatic
  zero. Full is every logical processor, Medium is 60 percent and Low is
  40 percent, truncated, at least one. Every software video encoder, and
  every decoder that implements frame or slice threads, receives that
  whole count. Picture height does not reduce it: a 360p item and a 4K
  item ask for the same pool, and a batch fills the machine by running
  several items. Hardware, audio, subtitles and codecs without a threaded
  implementation stay at one CPU thread. x265 keeps the count as its pool
  and chooses frame threads from that pool size so the workers have frames
  to encode. x264 keeps one lookahead thread. VP9 stays capped by its row
  count. SVT-AV1 gets the matching level. Alchemist should set `Resources`
  and leave `ThreadBudget` at zero. A positive `ThreadBudget` is an
  explicit per-item core ceiling, still not divided by height.

### Fixed

- A Full job may still FineTune a thread key (`lp`, `threads` and the other
  encoder thread options). Medium, Low and an explicit `ThreadBudget` keep
  rejecting that override. The blanket rejection was failing SVT-AV1 cancel
  and the VP9 explicit-thread encode as soon as Full itself wrote a thread
  count.

[Unreleased]: https://github.com/StormByte-Suite/StormByte-Multimedia/compare/3.3.3...HEAD

## [3.3.3] - 2026-12-27

### Changed

- Local file readers cap the cache at the smaller of 256 MiB or one
  sixty-fourth of available RAM, with a 1 MiB floor. The configured
  `ReadAhead` is a 1 MiB floor. The live window grows toward that cap only
  while the consumer lags the origin, which requires the unreleased
  `BufferedReader` prefetch. The 64 KiB FFmpeg read callback is unchanged.
  Local writers use the same 256 MiB / one-sixty-fourth cap. `BackPressure`
  stays four device windows and is the lookback kept across a pressure
  flush. Both require the unreleased Buffer writer. The Buffer version pin
  stays at 4.0.0 until the next bump.
- Automatic queue depths follow a supplied byte allowance instead of the
  fixed profile of 27 video frames and 8 packets. `QueueBytes` is that
  per-queue allowance; when it is unset, a limited `Budget` is divided
  across the plan's audio and video lanes (three queues each). Video depth
  is the allowance divided by the source frame weight (2 bytes per pixel),
  clamped to [2, 240]: a 386p frame goes deep inside a modest allowance and
  a 4K frame stays at a handful. Packet, audio and demux depths assume
  16 KiB per item and clamp to [2, 32], so extra RAM cannot leave remuxed
  audio tens of seconds ahead of the encode. Explicit `Bounded` and
  `Unlimited` limits are unchanged, and a plan with neither `QueueBytes`
  nor a limited `Budget` keeps the previous profile. A configured
  `QueueBytes` smaller than one source frame is raised to that frame when
  the queue is installed, so a single frame is not rejected; the shared
  budget is not raised. Alchemist should leave the element limits on
  Automatic and pass its own per-queue `QueueBytes` plus the session
  `Budget`.
- A host can reserve a per-job CPU share with `ThreadBudget`. Zero still
  means the profile default, so Full alone may use every logical processor.
  A positive share is applied per encoder family: x264 and x265 get that
  many threads, x265 also sets `pools` and keeps one frame thread, VP9 is
  capped by its row count, SVT-AV1 gets the matching parallelism level,
  and Kvazaar gets `threads`. Hardware encoders (NVENC, QSV, VAAPI,
  VideoToolbox, AMF and the other device backends) keep one CPU-side
  thread. Decode uses one thread on a small share and at most four on a
  large one. VMAF is capped by the same share.
- x265 keeps the reserved share as its worker pool and picks frame threads
  from that pool size instead of forcing one frame. One frame cannot fill a
  pool on a small picture, so eight SD encodes left the machine near half
  idle. A 4-thread share now uses two frames; a 31-thread 4K share uses six.

### Fixed

- Estimate source-frame weight from inside `Ceiling`. The helper was a
  free function, so it could not read the private plan snapshot and the
  library failed to compile.
- Do not dereference a plan snapshot that was never taken. A failed source
  probe or an unknown destination container leaves it empty, and sizing the
  queues from it crashed the rejection path.

[3.3.3]: https://github.com/StormByte-Suite/StormByte-Multimedia/compare/3.3.2...3.3.3

## [3.3.2] - 2026-11-13

### Fixed

- Keep MPEG-4 Part 2 decoding in software for preview and conversion, including
  Auto mode, to avoid corrupted hardware-decoded GMC frames without an extra
  input scan. Hardware encoding and automatic acceleration for other codecs
  are unchanged. Works with bundled and system FFmpeg without FFmpeg patches.

[3.3.2]: https://github.com/StormByte-Suite/StormByte-Multimedia/compare/3.3.1...3.3.2

## [3.3.1] - 2026-11-12

### Added

- Add `EncoderInfo::PrivateOptions()` and `GenericOptions()` to enumerate FFmpeg
  encoder option metadata separately, filtered for encoding and the media type.
  Packed library parameter dictionaries remain single FFmpeg options.
- Add `EncoderInfo::OptionChoice()` to resolve numeric option values to FFmpeg's
  named choices without changing the existing numeric default metadata.

### Fixed

- Preserve sparse subtitle remux ordering and publish terminal progress at EOF,
  with regression coverage for queue depths and interleave behavior.
- Correct sparse interleave timing and retry-aware activity test expectations.

[3.3.1]: https://github.com/StormByte-Suite/StormByte-Multimedia/compare/3.3.0...3.3.1

## [3.3.0] - 2026-11-10

### Added

- Add retained per-worker activity through `StageTelemetry::Activity()` and
  `TopologyStage::Activity`: coherent live/open-interval wall times for setup,
  exclusive processing, input/output/shared-budget waits, cooperative pause
  and explicit unclassified time, with worker identities, execution
  generations, coverage and immutable terminal samples. Demux feeders are
  independent execution domains; decode, filters, encode, remux, mux and
  inspection/VMAF use the same instrumentation. Preserve existing counters,
  queue policies and optimization settings. Requires Buffer 4.0.0 retagged
  with `AdmissionWaitObserver`; document limitations and Alchemist delta
  calculations in [the activity guide](doc/pipeline-activity.md).
- Add independent queue element limits, logical payload-byte limits and shared byte budgets through `Pipeline::BufferingPolicy`, backed by StormByte Buffer 4.0.0 weighted queue admission. Stage snapshots expose effective queue limits, occupancy and backpressure counters.
- Add `JobTelemetry::Topology()`: a thread-safe, owned snapshot of the latest run's real stages (kind, track, media, filter family and position, pipeline order) and their unique Buffer queues (consumer, producers, input/output/pending role, full `Buffer::QueueSnapshot`), plus deduplicated `Buffer::BudgetSnapshot`s with stable ids even for budgets already closed. Requires Buffer 4.0.0 retagged with `ByteBudget::SharesIdentity`. `Complete` reports lost bookkeeping, `RecorderFailed` an unavailable recorder, and `Unfrozen` a teardown whose final copy could not be allocated. Readable while running, paused, after cancel or failure and after the `Transcoder` is destroyed, with live versus final state.

### Fixed

- Join demux feeder threads while their owning stage and its synchronization
  state are still alive, including when a decoder fails during startup.
- Prefer the decoder's best-effort presentation timestamp when available, even
  when the raw frame PTS is present, reducing duplicates in reordered MPEG-4
  AVI transcoding. Retain the raw PTS and delayed-frame fallback when no
  best-effort timestamp exists. Misflagged packed MPEG-4 streams can still
  produce a duplicate decoded reference and shift the subsequent presentation
  timeline, including the final frame; this FFmpeg limitation remains under
  investigation.
- Preserve the decoded video time base independently of the nominal frame
  rate when opening video encoders, instead of quantizing variable-frame-rate
  timestamps to the nominal frame duration. Preserve nominal duration when an
  encoder omits packet duration. For MPEG-4 Part 2, select a compatible clock
  within its 16-bit VOP limit and fail explicitly if a presentation timestamp
  cannot round-trip at the source clock precision. Preserve the source clock
  when a video filter replaces a frame without specifying its own. Regress
  sub-frame VFR with H.264, SVT-AV1 and VP9, and 90 kHz input with MPEG-4
  and Xvid.
- Intentional Running/Paused transcoder cancellation now ends in `Aborted`,
  not `Error`. Wake and join in-flight stages before reporting cancellation,
  distinguish expected queue closure from admission failures, preserve genuine
  failures racing with cancellation, and release shared byte-budget reservations
  without closing the budget. Cover mixed libx265/remux jobs, paused cancellation,
  in-flight filter failures, allocation-free cancellation and budget reuse.
- Bound FFmpeg's mux interleave delta to a positive 0.25-1 second media-time
  window, including mixed encoded video/remux jobs with sparse or initially
  empty subtitles. Queue depth and header-startup timestamp span no longer
  enlarge that window to 60 seconds or beyond. Preserve the separate
  audio/video encoder-skew guard and encoded-subtitle progress ordering.
  Regress progressive writer delivery before encoder EOF with libx265
  lookahead/B-frames, one-packet and deep queues, a 1 MiB shared budget,
  sparse/empty subtitles and cancellation; verify DTS, A/V interleave, exact
  remux payloads and subtitle timing.
- Configure pipeline queue byte limits and shared accounting before publishing
  newly wired inputs to producers, including clone and redirected-clone lanes.
  Applying a late element ceiling now preserves the existing budget even when
  packets are already queued, fixing timing-dependent subtitle encode and
  Dolby Vision remux failures on macOS and ARM64 CI.
- Preserve producer writer holds and EOF propagation while staging newly wired
  queues; test initial reservations, late ceilings, clones and multiple writers.
- Apply the Plan's policy to inputs wired before Plan binding and install
  initial element ceilings before producer publication. Regress the Alchemist
  three-second FFV1/two-FLAC remux with one-packet queues, a 1 MiB queue-byte
  limit and an 8 MiB shared budget across repeated fluent and manual jobs;
  compare compressed payloads byte-for-byte and verify queue peaks and release.

[3.3.0]: https://github.com/StormByte-Suite/StormByte-Multimedia/compare/3.2.0...3.3.0

## [3.2.0] - 2026-11-09

### Added

- Track title and language can be removed as well as replaced: `Transcoder::Track::RemoveTitle()` and `RemoveLanguage()` write the track without the source tag. The same calls exist on `Config::Base` and on `Muxer` per output index.
- File-level tags can be replaced or removed with `Transcoder::Tag(FileTag, value)` and `Transcoder::RemoveTag(FileTag)`; tags without an edit are still copied from the source. `Muxer::Tag` and `Muxer::RemoveTag` do the same for manually wired pipelines.
- `Metadata::FileTag` and `Metadata::StreamTag` name the editable tags, and `Metadata::File::Tag(FileTag)` reads any of them as text.
- `Container::Stores(FileTag)`, `Container::Stores(StreamTag)` and `Container::SharedTitle()` report which tags a written file keeps, so applications can warn before writing tags that the output format drops. Ogg-based containers report a shared title: their file title is stored in each track's TITLE comment, and a file title edit now replaces those track titles too.

### Fixed

- Audio-only output progress advances with every newer audio timestamp instead of freezing after the first packet, including when video tracks from the source are omitted. Mixed video/audio outputs retain the video clock as their progress reference.
- MP4 and MOV track titles are read back from the `name` atom where FFmpeg writes them, so a track title survives an MP4 round trip.
- FFmpeg codec aliases are only resolved within their own media kind. The H.264 alias `avc` is FFmpeg's name for the On2 AVC audio codec, so `Codec::Decoders()` listed the audio decoder `on2avc` for H.264, and read access and muxer support were also checked against it.

[3.2.0]: https://github.com/StormByte-Suite/StormByte-Multimedia/compare/3.1.0...3.2.0

## [3.1.0] - 2026-11-06

### Added

- `SimplePlayer::Diagnostics()` exposes the opened video decoder name, actual decoded-frame backend (`Unknown` until the first frame, `Software` or `Hardware`) and hardware device name without private FFmpeg types. Thread-safe, cumulative counters separate pressure-skipped and sink-delivered pictures, observed audio-starvation episodes and conversion throughput. Conversion-stage wall times cover download, HDR linearization, tone mapping, output color conversion and RGBA packing. Counters reset on Open, survive seek/stop/close; decoder identity clears when the decoder closes. Display's virtual interface is unchanged; SimplePlayer's existing object layout and virtual interfaces are unchanged (additive API, no new consumer rebuild requirement beyond existing ABI changes).
- Reproducible headless measurement mode in the preview tests and `test/measure_preview.sh`: three baseline and three transient CPU-contention runs per source, with an optional `auto` or `software` decode policy for like-for-like comparison. A clocked sink consumes RGBA8 without deferred frame retention; this is not an Alchemist/OpenGL/device benchmark.

### Preview software measurements (2026-11-06)

Linux x86-64, i9-13900KF, 32 available processors, Release Clang 22.1.8/libc++,
x86-64-v3, no PGO, system FFmpeg 9.0.2/zimg 3.0.6. Defaults unchanged:
750 ms preload, 2 s read-ahead, 500 ms audio advance, 128 MiB/256 events.
Each fresh process plays four wall seconds after its first delivery, seeks to
6 s (SDR/Opus) or 10 s (4K), then plays one second. Startup includes Open/probing;
seek includes reconstruction and first delivery. Contention is a separate
32-thread process busy for two seconds starting one second after launch;
it does not necessarily overlap startup/seek. Baseline runs precede contention
runs, so cache/thermal effects and other host load preclude causal comparisons
of startup numbers. Three repetitions per cell; values below are medians,
except peak RSS is the maximum across repetitions. Counts include post-seek
delivery, not discarded seek-trim or queued-at-close frames.

| Source / load | Startup ms | Seek ms | Peak RSS MiB | Queue peak MiB | Delivered / skipped | Audio underruns | Conversion fps |
|---|---:|---:|---:|---:|---:|---:|---:|
| SDR 1080p24 H.264 + AAC / baseline | 424 | 259 | 424.5 | 126.7 | 122 / 0 | 0 | 476.6 |
| SDR / contention | 241 | 129 | 415.4 | 126.7 | 122 / 0 | 0 | 665.5 |
| HDR10 3840x2160 PQ HEVC 23.976 + E-AC-3 / baseline | 505 | 2844 | 1020.3 | 127.3 | 121 / 0 | 0 | 31.2 |
| HDR10 / contention | 484 | 2731 | 1020.0 | 127.1 | 106 / 15 | 0 | 25.1 |
| Dolby Vision profile 7, 3840x2160 PQ HEVC 23.976 / baseline | 501 | 904 | 969.2 | 126.8 | 112 / 6 | 0 (range 0-6) | 23.5 |
| Dolby Vision / contention | 982 | 1014 | 817.7 | 126.8 | 78 / 19 | 3 | 14.2 |
| Mono Opus 48 kHz, 20 ms blocks / baseline | 6.1 | 5.7 | 61.2 | 0.275 | 0 / 0 | 0 | N/A |
| Opus / contention | 6.0 | 5.4 | 60.6 | 0.275 | 0 / 0 | 0 | N/A |

SDR and Opus are generated test signals; HDR10 uses local
`test_alita_30s.mkv`, Dolby Vision uses local `test_anillos_30s.mkv`
(profile 7 RPU + enhancement-layer configuration). Dolby Vision here means
the available PQ base-layer preview, not Dolby Vision rendering. Auto chose
software (`h264`/`hevc`) in every run while the NVIDIA driver was being
reinstalled; hardware results with the restored driver follow below.

Median stage wall milliseconds per converted frame:

| Source / load | Download | Linearization + input color | Tone mapping | Output color | RGBA allocation/packing |
|---|---:|---:|---:|---:|---:|
| SDR / baseline | N/A | N/A | N/A | fused | 2.098 |
| SDR / contention | N/A | N/A | N/A | fused | 1.503 |
| HDR10 / baseline | N/A | 6.952 | 7.127 | 5.056 | 12.584 |
| HDR10 / contention | N/A | 9.425 | 8.389 | 7.152 | 14.325 |
| Dolby Vision / baseline | N/A | 9.689 | 8.941 | 7.229 | 16.736 |
| Dolby Vision / contention | N/A | 17.907 | 12.072 | 12.427 | 25.682 |

Packing/allocation is the largest individual measured stage in these 4K
software runs, while combined HDR color/linearization/tone mapping costs more.
Stage timings include graph setup and scheduling stalls, not summed CPU time
of internal workers. SDR swscale fuses color conversion and packing and cannot
be honestly split without changing the implementation. Audio-only has no video
conversion. Process RSS substantially exceeds the pending-payload cap because
decoder references, conversion scratch and library allocations are separate.
Dolby Vision varies materially (baseline throughput 16.0-31.8 fps); increasing
buffering cannot cure sustained sub-real-time processing. These short,
headless observations do not justify changing defaults or claiming end-to-end
smoothness. GPU backends and native HDR remain future work.

### Hardware preview measurements (2026-11-06)

Linux x86-64, NVIDIA GeForce RTX 4080, driver 620.70.06, system FFmpeg 9.0.2.
The source is the 1920x1080 HEVC Main 10 test clip
`test/files/video/bluray_like_hdr10.mkv`, stream-copied in a loop to a temporary
30.25-second file so the same short fixture supports four seconds of playback,
a 10-second seek and one second of post-seek playback. Three fresh-process
repetitions per cell. Baseline runs precede contention runs. For contention, a
32-worker CPU load starts one second after launch and runs for two seconds.
Values are medians except peak RSS (maximum).
`auto` selected FFmpeg's `hevc` decoder with backend `Hardware` and device
`cuda` on every run; `software` selected the same decoder with backend
`Software`.

| Decode / load | Startup ms | Seek ms | Peak RSS MiB | Queue peak MiB | Delivered / skipped | Audio underruns | Conversion fps | Download ms/frame |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| CUDA / baseline | 395 | 281 | 672.6 | 127.5 | 120 / 0 | 0 | 66.1 | 1.291 |
| CUDA / contention | 316 | 191 | 662.7 | 127.5 | 120 / 0 | 0 | 70.3 | 1.492 |
| Software / baseline | 185 | 226 | 432.9 | 127.5 | 120 / 0 | 0 | 104.9 | N/A |
| Software / contention | 173 | 231 | 445.3 | 127.5 | 120 / 0 | 0 | 96.2 | N/A |

This confirms working hardware decode and nonzero frame-download cost, but
this 1080p workload did not improve preview conversion throughput or process
RSS over software decoding. All measured frames were delivered and no audio
underruns were observed. Startup/seek differences under contention are not
causal evidence because runs are short and the load does not overlap every
phase. The repeated 1080p fixture is not a substitute for native long-form 4K
or consumer-side OpenGL upload measurements; keep buffering defaults unchanged.

### Changed

- Retain preview buffering defaults; the measured 1080p CUDA workload did not improve throughput or process memory over software decoding.
- Watermark is several times faster, especially in front of hardware encoders, where the CPU filter stage limited the whole job (4K HDR10 into NVENC: from about 26 to about 76 fps; 88 fps without a watermark). The logo's per-pixel blend weights and PQ encoding are precomputed once, the blend runs across worker threads, the untouched picture is copied while the logo rectangle is processed, and letterbox detection samples luma in place instead of converting every probed frame. Output on planar formats is bit-identical to the previous release.
- ABI: `Filter::Video::Watermark` has new private members; consumers must be rebuilt.

### Fixed

- Watermark composites semi-planar frames (NV12, P010 and similar, as produced by hardware decoders) in linear light like planar ones. Previously they fell back to a full-frame 8-bit RGBA path, which was slow and reduced 10-bit/HDR precision. Zimg conversions also accept any semi-planar YUV layout and depth through its planar equivalent.
- MPEG-4 Part 2 (DivX/Xvid) is now writable: the encoder table lists FFmpeg's native `mpeg4` encoder (preferred, no external library) and `libxvid` when available. Previously the codec was read-only even though FFmpeg could encode it, so applications such as Alchemist could not offer it for AVI or other containers. Their VBV buffer is only set together with a maximum bitrate, as these encoders require.
- Degrain reuses its measurement pictures and previous encode input instead of allocating a full picture per frame. The C heap no longer fragments as the source gets longer, so resident memory stays bounded across both passes; previously it rose by about one picture per frame until long or 4K sources became impractical.
- Preview live audio switching no longer blocks while video conversion is slow. The switch stopped the decode worker and waited for it, but a decoded picture waiting for space in the two-picture conversion queue ignored that stop. One slow conversion (for example a hardware decoder or GPU transfer stalling on a virtualized macOS runner) therefore delayed `SelectTrack`, and back-to-back switches delayed the following pictures beyond the read-ahead. The picture now takes one extra queue slot when decoding stops, so the switch returns immediately and no frame is lost. `preview.test_live_audio_selection` reports the frame and switch timeline if its 500 ms frame-interval bound fails.

[3.1.0]: https://github.com/StormByte-Suite/StormByte-Multimedia/compare/3.0.0...3.1.0

## [3.0.0] - 2026-11-04

### Added

- Linux amd64/arm64 releases for glibc/musl and GCC/libstdc++ or Clang/libc++, with matching binary dependency archives.
- Installed `FindStormByteMultimedia.cmake` with transitive Base, Buffer, Logger and System targets. Package discovery tests configure, link and run consumers against both the installed prefix and an extracted ZIP.
- Regression coverage for caller-controlled optimization flags, bundled SIMD configuration, FFmpeg intrinsics probes and the AArch64 swscale signed scalar tail.
- `WITH_LUNASVG=SYSTEM` links an installed LunaSVG 3.5 or newer through its CMake package instead of building the bundled checkout. `BUNDLED` remains the default and keeps the static build with system font loading and the font-face cache disabled.

### Changed

- Require StormByte Base/Buffer/Logger/System 3.0.0 and BuildMaster 2.1.5. CI keeps GPL/nonfree ON/OFF coverage, macOS Apple Clang and Windows clang-cl.
- Align the common optimization and PGO modules with the suite: the shared action selects architecture-specific CPU baselines; each release build installs and uploads its own PGO/LTO archive without a final publish job.

### Fixed

- Synchronize preview cancellation with the worker wait mutex to prevent missed wakeups and intermittent hangs during close, stop or failure cleanup.
- Keep live audio-switch regression tests away from fixture EOF on slow/instrumented builds; avoid logging successful transcoder progress assertions on every poll.
- Optimize bundled FFmpeg BM3D block matching with exact integer distance accumulation and early rejection above the unchanged matching threshold, reducing atomic PGO instrumentation overhead without changing denoising parameters.
- Join inherited Unix PGO library paths with `:` rather than `;`.
- Backport FFmpeg's AArch64 swscale signed intermediate load and repair Meson NEON/SSE2 intrinsics probes and NEON MPEG source selection. The native AArch64 `ops_asmgen` build tool now receives FFmpeg's feature macros, so glibc declares `strdup`.
- Presume Opus NEON on ARM64 without requiring runtime detection, while preserving 32-bit ARM detection. Recognize uppercase `ARM64` in Tesseract and zimg SIMD configuration.
- Work around the GCC/fortify-headers LTO link failure in bundled Tesseract on affected Alpine toolchains without disabling LTO or fortify. Musl CI and release builds install `xxd`, which bundled VMAF needs to embed its models.
- Avoid a GCC 16 internal compiler error in the AArch64 PGO training build: with atomic profile counters, late instruction combining broke NEON reductions in bundled SVT-AV1 and libaom. Only the instrumented build disables that pass; the optimized build is unchanged.

[3.0.0]: https://github.com/StormByte-Suite/StormByte-Multimedia/compare/2.0.0...3.0.0

## [2.0.0] - 2026-11-02

### Added

- Per-instance `PreviewBuffering` constructor policy configures initial preload, decoded read-ahead, audio delivery advance and hard byte/event limits. Defaults are 750 ms preload, two seconds read-ahead, 500 ms audio advance and 128 MiB/256 pending events, allocated on demand. Invalid policies are rejected; configuration is immutable for the player's lifetime and does not change `Display`'s virtual interface.
- Independent `DecodeAcceleration::Auto`/`Software` policy for preview and transcode video decoders, configurable per transcode lane with `Track::Acceleration(...)`. Auto selects only FFmpeg-advertised hardware configurations supported by an initialized device (VideoToolbox, D3D11VA/DXVA2, CUDA/NVDEC or VA-API as built), then falls back to software if device creation or decoder opening fails. Hardware-decoded frames are downloaded with frame properties preserved before CPU preview/filter processing; decoder selection remains independent of encoder pins, feature enforcement and remux.
- Optional `HDRDisplay` preview extension delivers PQ/HLG frames as RGBA16LE with colorimetry and available mastering/content-light metadata; the default `Display` interface remains unchanged.
- SDR preview now tone-maps PQ/HLG frames through linear light and converts them to BT.709 before producing RGBA8. Neither preview mode claims Dolby Vision rendering.

### Fixed

- Video color conversion and HDR tone mapping run independently of audio decoding. A bounded two-picture pending queue skips overdue video under processing pressure after initial prebuffering, rather than serializing expensive image conversion with PCM decoding. Paused previews keep their target image and skipped frames are reported when workers stop.
- Preview fills a bounded decoded cushion before starting playback or a reconstructed seek, keeping its timeline frozen during preparation. Default playback queues can retain up to 128 MiB/256 events, and audio delivery allows 500 ms of device headroom to absorb temporary CPU scheduling stalls; individual units and paused previews retain their 64 MiB limits. These buffers do not compensate for sustained decoding below real time.
- The optional live-audio test input uses `_dupenv_s` with scoped CRT cleanup on Windows, avoiding the deprecated `getenv` warning without suppressing diagnostics or changing the default fixture.
- Skewed-interleave scheduler regressions explicitly use software decoding while retaining their 50 ms audio-underrun, 100 ms A/V-alignment and 500 ms delivery-gap limits. Separate Auto cases retain both fixtures, playback, live audio switching, bounded re-enable silence and epoch checks, and both policies verify consecutive video timestamps without missing frames. Auto includes an intentional 600 ms display stall rather than treating hardware/device delivery latency as a scheduler timing guarantee; macOS CI decoded the repaired fixtures successfully but exceeded the original wall-clock limits. Phase logs and buffered per-picture wall/media timestamps, audio-clock/queue snapshots and reset counters are printed on assertion failure as well as success without logging inside delivery callbacks.
- Decoded preview read-ahead is bounded per stream rather than globally: a stream may run past the two-second horizon only while another selected audio/video stream still lacks data inside it, so files whose audio or video packets are stored seconds later than the other stream stay in sync instead of drifting about one second (audio stored 3 s late) or presenting video one second late (video stored 3 s late). Queue limits still bound memory, and live audio re-enable latency stays at the horizon plus any storage skew. New skewed-interleave fixtures cover both directions. Their authoring tool now keeps the leading H.264 packets that Matroska demuxing leaves without a decode timestamp, so both fixtures start at their IDR frame and decode without missing references under hardware decoders such as VideoToolbox.
- Live audio re-enable and track changes no longer leave many seconds of silence: decoded read-ahead is bounded to two seconds of presentation time (subtitles, paused previews and switch stops are exempt), so new audio from the retained demux cursor arrives within that window instead of after up to 256 queued small video frames (over 10 s). Video continuity, epochs and the no-seek live-switch contract are unchanged; the effect is independent of hardware or software decoding.
- The embedded OCR model-reader test matches the allocating `TessData` exception contract, fixing its compilation with bundled language data.
- The private scoped-logger declaration exposes its allocating contract consistently with its implementation and guarded stage callers.
- Pipeline runtime and graph-wiring allocation failures mark stages/jobs as failed and wake their peers without formatting another allocating error; partially registered stage links are rolled back, and teardown continues when diagnostics cannot allocate.
- Codec configuration and settled-track moves propagate their allocating map construction contracts, including vendor-option forwarding.
- Filter lifecycle, queue, measurement and save boundaries report allocation failure without terminating; allocating filter constructors and chain-formatting helpers propagate to those guarded boundaries.
- Backend decode/encode/mux/queue entry points handle allocation failures through their existing owner failure state rather than terminating in nested helpers.
- FFmpeg/OCR owning results and metadata helpers propagate allocation failures instead of terminating. Encoder contexts, filter graphs, HDR metadata buffers, decoder look parameters and OCR text retain RAII ownership during failed construction.
- Analytics/filter report snapshots and their owning map constructors propagate allocation failures consistently through the virtual interface instead of terminating inside a `noexcept` override.
- Allocating pipeline stage/filter constructors and attachment helpers propagate allocation failures instead of terminating; partial filter construction releases its private state, and worker/tap startup signals failure without allocating.
- The live audio track cycling regression uses a fixed long synthetic stream instead of exhausting a two-second clip during instrumented decoding; all six track changes retain the same epoch, timestamp and inter-frame timing checks.
- The preview seek/epoch regression waits for both clock progress and its required three displayed frames before pausing, instead of assuming asynchronous video delivery has caught up with the audio clock.
- Preview test waits honor the existing instrumented test deadline instead of failing after five seconds; CTest allows that deadline and teardown to complete under ASan/PGO, while normal-build waits and functional assertions remain unchanged.
- Duration pipeline tests allow the existing instrumented in-process deadline to finish under ASan/PGO instead of being killed by CTest after 20 seconds; the duration-hint regression passes unchanged in 26 seconds under strict sanitizers.
- Bundled Vorbis packs decoder search hints through unsigned bit patterns instead of shifting a signed value into its sign bit.
- Bundled x265 guards the final coefficient-group neighbor lookup against a shift by 64; 4,368,000 isolated context comparisons preserve the reference results.
- Bundled x265 decodes diamond-search directions directly from their two-bit fields without overflowing signed shifts.
- Bundled FDK-AAC scales signed minimum-SNR logarithms through unsigned bit patterns.
- Bundled FDK-AAC normalizes signed intensity-stereo correlation products and input spectra without negative left shifts.
- Bundled SVT-AV1 loads four-byte convolution and packing fragments with its existing unaligned-safe helper.
- Bundled FFmpeg releases generated Dolby Vision RPU buffers after x265 consumes them, fixing a per-frame leak.
- Bundled x265 releases owned Dolby Vision RPU copies when frames are reused or destroyed, fixing a separate per-frame leak.
- Bundled SVT-AV1 stores the second short SIMD row without signed halfword-assembly overflow or scalar alignment requirements.
- Bundled FDK-AAC normalizes signed channel correlations and in-phase/out-of-phase mixed intensity spectra through unsigned bit patterns.
- Bundled FDK-AAC scales signed threshold logarithms and their exponent corrections without negative left shifts.
- Bundled SVT-AV1 loads four-pixel AVX2 SAD rows without assuming scalar alignment.
- Bundled SVT-AV1 loads short SSE4.1 rows without assuming scalar alignment.
- Bundled SVT-AV1 reads restoration tails at their natural width and uses unaligned-safe loads for wider fragments.
- Bundled SVT-AV1 loads four-byte joint-convolution rows without assuming scalar alignment.
- Bundled Vorbis reuses each residue configuration shared between short and long encoding modes, avoiding a 2,848-byte leak during surround encoder setup even when the encoder is correctly cleared.
- Bundled FDK-AAC widens negated MDCT folding samples through bounded multiplication, preserving the full PCM range without undefined signed left shifts.
- Bundled FDK-AAC converts signed scalefactor estimates and bit-cost differences to fixed-point values through unsigned bit patterns instead of negative signed shifts.
- Bundled Kvazaar reads exactly four coefficients in four-tap vertical chroma interpolation, preventing a global-table overread when selecting its final filter row.
- Bundled FDK-AAC scales signed LPC analysis residuals and synthesis state through unsigned bit patterns instead of undefined negative left shifts.
- Bundled Kvazaar reads byte-addressed SSE4.1 SAD reference and picture fragments without scalar alignment assumptions; an isolated sanitizer check verifies 15,872 cases against scalar SAD calculations.
- Bundled FDK-AAC normalizes signed PARCOR-to-LPC work-buffer coefficients through unsigned bit patterns before converting coefficient precision.
- Bundled Kvazaar copies half- and quarter-pixel block fragments without scalar alignment requirements, preserving backward traversal for overlapping row shifts.
- Bundled FDK-AAC normalizes signed TNS spectral samples through unsigned bit patterns while retaining its measured headroom and rounding.
- Bundled Kvazaar reads vertical interpolation row fragments with unaligned-safe SIMD loads and copies four-byte output fragments without scalar alignment assumptions.
- Bundled FDK-AAC normalizes signed psychoacoustic spectral samples and doubles bounded scale differences without left-shifting negative values.
- Bundled FDK-AAC clamps negative saturated-left-shift results correctly when the shift reaches or exceeds the destination width, verified against widened reference calculations for 8-, 16-, 24- and 32-bit outputs.
- Bundled Kvazaar's AVX2 SAO edge-distortion callback matches its strategy's offset-parameter type, avoiding incompatible indirect calls.
- Bundled FDK-AAC normalizes signed MDCT band spectra through unsigned shifts and doubles bounded signed energy-exponent differences with multiplication.
- Bundled FDK-AAC scales signed scalar samples and in-place values through unsigned bit patterns; saturating scaling uses widened multiplication after its headroom check.
- Bundled Kvazaar's AVX2 quantizer matches the registered quantization strategy function type, avoiding calls through incompatible const-qualified parameter signatures.
- Bundled x265 skips residual-cost division when rate control disables amortization near the end of a known-length encode, avoiding zero divided by zero and NaN-to-integer conversion in partial and final accounting.
- Bundled FDK-AAC widens signed PCM samples and doubles high-pass state for block-switch energy analysis without left-shifting negative values.
- Bundled FDK-AAC doubles generic fixed-point products without negative signed shifts, preserving full-scale bit patterns; an isolated sanitizer check covers all multiply variants against a widened reference.
- Bundled Kvazaar copies four-pixel planar and filtered DC reference edges into scalar temporaries without assuming four-byte input alignment.
- Bundled x265 uses its existing bounded multiplication implementation for signed motion-vector scaling in every build, avoiding left shifts of negative coordinates.
- Bundled FDK-AAC performs checked saturating left conversions with widened multiplication, preserving both saturation limits without shifting negative signed samples.
- Bundled FDK-AAC reconstructs signed power-of-two exponent integer parts through widened multiplication instead of undefined negative left shifts.
- Bundled SVT-AV1 loads and stores four-pixel CDEF row fragments through existing unaligned-safe eight-byte helpers, preserving row and SIMD lane order.
- Bundled Kvazaar reads filtered 8x8 DC-prediction reference edges with unaligned-safe eight-byte SIMD loads.
- Bundled Vorbis doubles bounded negative floor-post deviations with multiplication, preserving their encoded mapping without undefined signed shifts.
- Bundled x265 accesses temporal-filter estimator scratch only when temporal filtering is enabled, avoiding an uninitialized pointer in ordinary lookahead workers.
- Bundled FDK-AAC normalizes signed power-function exponent mantissas through widened multiplication instead of undefined negative left shifts.
- Bundled FDK-AAC normalizes signed logarithm exponents through widened multiplication instead of shifting negative values.
- Bundled Kvazaar copies reconstructed four- and eight-pixel rows without dereferencing potentially misaligned scalar output pointers.
- Bundled SVT-AV1 stores four-byte high-bit-depth deblocking tails without assuming four-byte destination alignment; the shared SSE2 store helper preserves the exact access width.
- Bundled SVT-AV1 reads full-precision two-tap coefficient pairs through the same unaligned-safe helper as the half-precision interpolation path.
- Bundled VMAF converts wavelet coefficients to unsigned before packing their high halves, avoiding signed left shifts while preserving the original packed coefficient values.
- Bundled OpenH264 constructs trailing-bit masks with unsigned arithmetic, avoiding signed overflow when a write leaves 31 trailing bits; an isolated sanitizer check verifies 1,000 bitstreams against a bit-by-bit reference.
- Bundled OpenH264 avoids shifting its bit accumulator by 32 when flushing an empty word or writing a full word into an empty accumulator.
- Bundled Vorbis bounds both indices used to interpolate noise-offset bands, avoiding an out-of-bounds read at the final band even when its interpolation weight is zero.
- Bundled x265 guards full-width partial-byte shifts in every build, not only builds configured with signed-overflow trapping.
- Bundled LAME computes negative subblock scalefactor gain adjustments using bounded multiplication instead of undefined signed left shifts.
- Bundled LAME writes bit-reservoir values through unsigned shifts rather than overflowing signed intermediates while packing MP3 output bytes.
- Bundled x264 worker callbacks use their declared thread-pool and pthread signatures, preserving encoder return values and avoiding calls through incompatible function-pointer casts.
- Bundled FDK-AAC widens signed fractional samples by representable multiplication, avoiding negative left shifts in `FX_SGL2FX_DBL`.
- Bundled VMAF's AVX2 integer ADM handles small coefficients before counting leading zeroes or rounding, avoiding `clz(0)` and negative shifts in lanes that are subsequently blended out.
- Bundled Vorbis packs negative Bark-window lower bounds through representable multiplication instead of undefined signed left shifts.
- Bundled x265 skips the zero-length copy from its initially null NAL buffer when allocating storage for the first output NAL.
- Bundled Kvazaar reads eight-pixel residual and prediction rows with unaligned-safe SIMD loads rather than dereferencing potentially misaligned `int64_t` pointers.
- Bundled SVT-AV1 uses unaligned-safe loads when packing level neighborhoods and reading two-tap interpolation coefficients, without changing row order or load width.
- Bundled FFmpeg translates constrained-baseline H.264 profiles to OpenH264's `PRO_BASELINE` rather than passing FFmpeg constraint flags as an invalid `EProfileIdc` value.
- Bundled FFmpeg pads externally owned Dolby Vision T.35 payloads before bitstream parsing, preventing out-of-bounds EMDF footer reads when AV1 metadata is supplied by libdav1d.
- Bundled FFmpeg initializes Opus hybrid delay pointers only for active channels, avoiding arithmetic on the absent second CELT buffer when decoding mono.
- NLMeans scratch allocation failures mark the filter and shared plan as failed instead of terminating through `noexcept`. Emergency stage/filter failure signaling, hopper aborts and failed-worker completion avoid allocating error text or shutdown snapshots; regressions exercise message-allocation fallback and reject allocations through the failed NLMeans worker's exit.
- Transcoder startup and coordinator allocation exceptions mark jobs failed without constructing emergency messages; allocating Plan/settled factories propagate into that boundary. Failure completion and cancellation avoid secondary diagnostic allocations, and telemetry summaries are skipped while unwinding. Focused regressions cover both allocation exception types, persistent coordinator exhaustion and cancellation.
- Subtitle wrappers preserve a non-throwing empty state if their shell cannot be allocated. Text/ASS construction reports allocation failure explicitly, discards partial rectangles, and subtitle codec adapters report `ENOMEM` rather than passing null shells into FFmpeg.
- Persistent coordinator-exhaustion coverage now includes real reader/writer teardown rather than retained test owners, and a separate regression checks an instrumented writer destructor under normal OOM. End-to-end unwinding requires the companion Base telemetry fix (`ce1baac`), which suppresses observational samples during exception cleanup.
- Sanitizer pipeline tests use the same extended processing deadline as profile-instrumented tests, so slow Debug/ASan filters are validated instead of being cancelled after 30 seconds; ordinary builds retain their existing deadlines.
- Encoders that do not preserve Dolby Vision now discard parsed Dolby Vision metadata and RPU side data before submitting frames, while encoders configured for Dolby Vision retain strict metadata validation. Frame submission failures report the specific metadata rejection or original FFmpeg error instead of only `failed to send frame`; regression coverage includes intentional metadata removal and required-metadata preservation.
- **Error messages:** decoder, encoder, filter, demuxer and muxer failures now identify the failed operation and include the underlying FFmpeg error where available. Generic messages such as `Failed to send packet` were replaced with actionable context, and previously ignored processing failures are now reported.
- Semiplanar NV12/NV21/P010 frames are normalized before planar-only zimg and VMAF processing, and P010 samples are checked against the 10-bit range before repacking.
- Matroska demuxing resets its parsing state after generic or byte seeks, so seeking after EOF can read packets again. Bundled FFmpeg includes an API/FATE regression test for byte-seeking back to the start.
- Bundled static FFmpeg on Linux links detected VA-API and DRM dependencies, fixing unresolved symbols when VA-API support is enabled.
- Video row and sample offsets are widened before stride multiplication to prevent signed overflow on large frames.
- Bitmap subtitle conversion rejects undersized positive strides and overflowing stacked geometry before reading or allocating.
- Degrain measurement widens luma-to-chroma coordinate multiplication before division, preventing signed overflow and incorrect chroma reads on valid frames with extreme aspect ratios; regression coverage includes wide and tall frames verified with undefined-behavior sanitization.
- NLMeans uses 64-bit squared sample differences and preserves the full range of native-endian 16-bit samples instead of treating them as 12-bit; full-range regression samples reproduce the original overflow under UBSan and match the scalar reference after correction.
- Sanitizer builds disable the unused bundled liblzma command-line sandbox, avoiding its Landlock configuration error when sanitizer flags are propagated to dependencies.
- Registry initialization, lookups and owned list snapshots propagate allocation failures instead of terminating through incorrect `noexcept` contracts. Private codec/container catalogs, stored identity construction and muxer resolution preserve that propagation; failed singleton initialization can be retried.
- Telemetry label/error operations, filter and step telemetry, stage registration, and owned snapshots propagate allocation failures, including the heap-backed optional memory counters, instead of terminating under incorrect `noexcept` contracts.
- File probing, container resolution, attachment capture and lazy duration scans propagate allocation failures; duration observers that throw are reported as interrupted scans and remain retryable.
- Plan construction, format resolution, validation and owned failure snapshots propagate allocation failures instead of terminating under incorrect `noexcept` contracts.
- Filter report snapshots, job reports and owned stage/job failure snapshots also propagate allocation failures.

### Changed

- **Breaking:** allocating public constructors, owning-value helpers and report interfaces no longer promise `noexcept`. Allocation failures may propagate to callers instead of terminating. Consumers must rebuild against the updated headers and review code that relies on nothrow construction, exception specifications or function-pointer types. Runtime worker callbacks retain their documented guarded failure behavior.
- Bundled builds use Base 2.2.3, Buffer 2.0.6, Logger 2.0.6 and System 2.1.3.

[2.0.0]: https://github.com/StormByte-Suite/StormByte-Multimedia/compare/1.1.0...2.0.0

## [1.1.0] - 2026-11-01

### Added

- Optional `Display::InvalidateAudio` flushes only PCM/device timing without changing the presentation epoch, video image or subtitle cues. Consumers opting in must rebuild against the updated Display interface; existing adapters default to the legacy global-seek selection path.
- `Multimedia::SimplePlayer` provides asynchronous media preview through a consumer-implemented `Display` for video, audio and subtitles, with play, pause, seek and track selection. Buffered inputs retain their dynamic type; `Stop()` rewinds the reader and `ReleaseReader()` transfers it still open for subsequent jobs, while `Close()` and destruction close owned input. Public preview contracts expose no FFmpeg, GUI-toolkit or operating-system types. This is preview support, not a replacement for a professional media player.
- Preview audio retains its actual decoded sample format, sample rate, planar/interleaved representation and ordered channel identities without resampling or downmixing; `Display` owns device conversion and speaker mapping. Presentation generations invalidate stale deliveries, device feedback supplies the audible clock, paused seeks reconstruct images and cues without playing audio, and EOF waits for presentation to drain.
- Optional `MultimediaPreviewDemo` implements a consumer-side SDL2 display with real video and source-channel-count audio, playback/track controls, automatic seek exercises and bounded PCM diagnostics. `ENABLE_PREVIEW_DEMO` defaults to OFF; `--smoke` uses three-second segments and `--listen` uses thirty-second segments. Synthetic preview regressions cover native audio, seeks with genuinely unknown duration, AVI AC-3 framing, subtitles, lifecycle failures and reader transfer into `Transcoder`.
- `Video::Watermark` accepts self-contained SVG logos from UTF-8 file paths and `Safe::Binary` buffers using pinned LunaSVG 3.5.0 and bundled PlutoVG 1.3.1. Logical width/height or viewBox dimensions follow the existing `designedFor` video-reference scaling; vectors rasterize directly at final paint resolution and reuse the pixel cache. Invalid geometry warns and passes frames through. External image paths and automatic system-font loading are disabled. Binary redistribution notices include the renderer's MIT, embedded STB MIT and incorporated FreeType Project License notices.
- `Pipeline::Transcoder::Resources(ResourceUsage)` configures Full (the historical default), Medium (about half the CPUs available to the process) or Low (up to two) before `Run()`. Reduced modes distribute a best-effort thread budget across active decode/encode lanes, pass codec thread limits and reduce decoded-video frame queues while retaining a two-frame minimum. SVT-AV1 receives a corresponding supported parallelism level rather than a thread count; that level is not a hard CPU limit. Native thread settings are selected only when FFmpeg exposes the relevant option; x265 uses one frame thread with a bounded worker pool, and Kvazaar receives its supported `threads` parameter. FFmpeg libraries, filters, drivers and encoders without usable controls may use additional resources; this is not a hard CPU or RSS limit. `FineTune` thread-control keys conflict with Medium/Low and fail instead of bypassing the policy.
- `EncoderInfo::Hardware()` identifies implementations registered as hardware-only using their existing feature metadata. Optional hardware configurations do not make a software encoder hardware-only.
- Read-only, Safe-compatible `DecoderInfo` and `Codec::Decoders(need)` expose decoder names, descriptions and known input capabilities. Lists keep FFmpeg's backend default first, followed by available table-ranked alternatives; generic and subtitle defaults advertise no unverified features. Pins with mismatched codec ids, hardware-only prerequisites or experimental requirements are not advertised. Feature-aware read access uses the same eligibility checks.
- Decoder capability rows correctly advertise multichannel AAC, Vorbis, Opus, FLAC and ALAC input support, and use the actual `libfdk_aac` decoder pin.

### Changed

- Reorganize the README around separate media-processing and preview workflows, distinguish the `Transcoder` facade from advanced pipeline wiring, and explain how to build a `Display` adapter, including threading, invalidation, audio negotiation, subtitle rendering, clocks, draining and reader ownership.

### Fixed

- Preview audio and video decoding warns and continues when FFmpeg rejects a packet with recoverable `AVERROR_INVALIDDATA`, matching the transcoder's behavior for legacy DivX/Xvid AVI files with invalid MP3 packets. Diagnostics identify the track, timestamp, packet size and error; other packet submission errors and frame decoding failures remain fatal.
- The three long-gap `mov_text` regression tests return a skip for SYSTEM FFmpeg releases through 9.0.2, which lack the custom bundled patch, instead of aborting PGO training. Bundled builds and newer SYSTEM releases retain the regression checks.
- Live audio-track selection with an audio-invalidation-capable Display keeps the video decoder, queued images, demux cursor and presentation worker running. Only the audio decoder is replaced; monotonic video timing bridges the silence until fresh audio timing becomes available. Disabled audio, repeated selections, paused selection and unsupported adapters retain explicit lifecycle behavior.
- AVI byte-clock AC-3 preview seeks verify and withhold a bounded incomplete preroll fragment before decoding the following complete frame, avoiding seek-time decoder failure without ignoring arbitrary invalid packets. Rounded audio timestamps follow the continuous decoded sample timeline rather than introducing false gaps; real discontinuities remain explicit. Preview callback failures are reported and contained during destruction.
- Video decoding uses FFmpeg's reconstructed presentation timestamp when the decoded frame has no original PTS, as with reordered MPEG-4 video in AVI. Delayed frames lacking both timestamps continue from the preceding timed frame's duration, including the final frame delivered during decoder drain. The recovered timing is retained on both the public frame and its native buffer, restoring encode progress and preventing invalid output timelines.
- Watermark opacity uses one BT.2020 graphics-white-normalized perceptual curve for SDR, PQ and HLG instead of separate SDR gamma and HDR PQ blends. Existing HDR graphics-white mapping is retained; only covered samples and their shared chroma samples are rewritten, leaving uncovered pixels and metadata intact.
- Bundled FFmpeg preserves sparse MP4/MOV `mov_text` subtitle timing across long empty intervals by splitting gaps into empty samples below the signed 32-bit duration limit (about 36 minutes at a microsecond timescale), without reducing timestamp precision. Subtitle clearing compares timestamps in each track's own time base and uses the absolute track end across fragment flushes; gap splitting only follows packets from that subtitle track, preserving other tracks' fragment timing. DTS validation accounts for `negative_cts_offsets`, detects non-advancing gap splits and propagates write errors. The final clearing sample uses the absolute track end, and `mov_text` sample durations stay aligned when applying edit lists to negative-start tracks, without changing other codecs. FATE regressions cover long gaps, negative starts, shifted DTS and fragmented audio with a different time base.
- OCR subtitle conversion no longer lets remuxed video/audio overtake pending subtitle cues. Ordered sparse-track watermarks keep empty intervals moving without waiting for the next forced subtitle, and the muxer waits for OCR work before advancing past its timeline. Encoder input ceilings now apply to source track identities, retaining bounded queues when output indices differ. The final subtitle awaiting a clear packet is also delivered at EOF.
- SVT-AV1 no longer crashes with an access violation in the 16-wide SSE2/SSSE3 sub-pixel variance kernels when the reference block is not 16-byte aligned (full-pel `x_offset == 0 && y_offset == 0` path used an aligned load).
- Remuxing a track into a container that does not understand the source codec tag (for example MP4 `mp4a` AAC into Matroska) no longer fails with `avformat_init_output failed: Invalid data found when processing input`; the muxer now drops an incompatible source tag, as FFmpeg does for stream copy.
- Restore Full-mode VMAF throughput: automatic analysis uses all process-available CPUs, and explicit worker counts are no longer reduced by a 16-worker or available-RAM cap. Full raw-video queues retain their 27-frame capacity and analytics input remains bounded to 32 looks, without RAM-based shrinking to just a few frames. Full prioritizes throughput rather than enforcing a process-memory cap.
- Restore balanced-mode throughput: Medium shares its half-CPU VMAF target across video contexts without a fixed four-worker limit or an additional codec-stage division. Its extractor estimate uses at most one quarter of available RAM, and raw queues retain their one-eighth RAM reservation with a 2 GiB maximum. Analytics input is capped at eight looks without halving the capacity twice. Low's CPU, worker, memory and queue policies are unchanged.
- Audio-only conversion and remux preserve embedded PNG/JPEG/BMP album artwork with ordinary file metadata, without requiring `Attachments()`. MP3 and AIFF use ID3 pictures (AIFF ID3 writing is explicitly enabled), native FLAC uses PICTURE blocks, Ogg Opus/Vorbis/FLAC use `METADATA_BLOCK_PICTURE` comments, M4A uses MP4 cover metadata and Matroska retains image attachments. Original image bytes and multiple pictures survive repeated remux without duplication; unnamed ID3 covers receive generated filenames only when Matroska requires them. Pictures never become ordinary video tracks or enter video encoders/filters. General attachments remain opt-in, video-output attachment policy is unchanged, and muxers without a native artwork route do not receive invented video streams. Fixed synthetic tagged 44.1 kHz MP3 and AIFF fixtures cover these paths, including Opus encoding at 48 kHz, explicit attachment selection and unsupported fonts.
- Video encoding adds minimal, centered, chroma-aligned black padding for verified concrete encoder restrictions: Kvazaar (multiples of eight), x264/x265 (chroma subsampling), native H.263/H.263+/RV20 (multiples of four) and WMV1/WMV2 (even width). No scaling or cropping changes the input picture or sample aspect ratio. Already compatible inputs, remux and unrelated encoders keep their geometry; other restrictions, such as baseline H.263's fixed picture sizes and hardware capabilities, remain explicit errors. Encoded metadata and logs report the padded size. Analytics remove only the borders recorded by their own encoder, avoiding artificial VMAF/PSNR/SSIM scaling while preserving intentional user transforms. A fixed synthetic 704x396 MPEG-4 fixture covers Kvazaar encoding to 704x400 and VMAF completion.
- Duration pause/resume tests stop throttling the synthetic reader after verifying the pause, avoiding artificial delays during the remaining scan and remux that could exceed the macOS CI timeout.
- Removed an unused Matroska muxer helper and avoided copying feature values in registry tests, clearing the corresponding Clang build warnings.
- Audio and video decoders now warn and continue after a packet submission returns FFmpeg's recoverable `AVERROR_INVALIDDATA`, instead of cancelling the entire job. This handles rejected MP3 packets in older DivX/Xvid AVI files, including loudness measurement passes. Packet warnings identify the track, serial, size and FFmpeg error; other submission errors remain fatal.
- Reduced resource policies now apply to VMAF workers and its pending-input hopper, including when a larger worker count was explicitly supplied. Medium shares its half-CPU libvmaf target across video contexts and Low retains one worker, additionally constrained by extractor-memory estimates. This substantially reduces libvmaf's resolution-dependent extractor memory without subsampling frames or changing the selected model. Reports expose the effective `threads` count. Filter frame caps, audio queues and compressed packet caps now also follow the selected resource policy, as do the PSNR, SSIM and XPSNR pending-input hoppers. Filter routes now receive the job Plan before their capacities and resource-sensitive operations are configured. In Medium and Low, raw-video queues share a RAM-aware reservation across active video lanes and three codec/filter queues per lane, with conservative high-depth frame sizing and a two-frame minimum. The reservation is at most one eighth of available RAM, additionally capped to 2 GiB in Medium and 256 MiB in Low. Analytics input no longer allows a 512-frame burst in Full: its maximum is 32 without RAM-based shrinking. VMAF's extractor pool has RAM- and resolution-aware limits only in reduced modes; Full keeps all requested workers. These are queue/extractor targets, not a hard RSS cap on native codecs or unpaired looks required by encoder latency.
- Reduced-resource SVT-AV1 encoding maps the per-stage target to a supported `lp` parallelism level instead of passing the thread count as the level. SVT-AV1 documents `lp` as a parallelism/buffering tier, not a processor count or hard thread limit; Full retains SVT's historical automatic level.
- Decoder discovery rejects video implementations whose advertised pixel formats are hardware-only, including FFmpeg's native `av1` decoder, which requires hardware acceleration despite not advertising the hardware capability flag. Software AV1 alternatives remain selectable and covered by real decoding tests.
- Windows Release builds no longer override the shared AVX baseline with a target-local `/arch:AVX2`. The override allowed clang-cl to emit Haswell-only instructions, including BMI1 `ANDN` in codec capability queries, causing `STATUS_ILLEGAL_INSTRUCTION` on Sandy Bridge and Ivy Bridge CPUs. Specialized dependency kernels retain their runtime CPU dispatch.

[1.1.0]: https://github.com/StormByte-Suite/StormByte-Multimedia/compare/1.0.0...1.1.0

## [1.0.0] - 2026-10-28

First public release. The entries below describe the initial API, supported workflows
and their build, lifecycle and media-preservation guarantees.

### Changed

- Bundled builds use Base 2.2.2, Buffer 2.0.5, Logger 2.0.5 and System 2.1.2.

### Fixed

- The codec-parameters wrapper explicitly befriends the private FFmpeg format-context wrapper, avoiding Microsoft's unqualified-friend extension and accidental lookup of the global C type.
- Duration-scan pause, resume and cancellation tests use the throttled test reader so unknown-size scans cannot finish before their progress heartbeat and bypass the operation under test.
- BuildMaster is pinned to 2.1.3 and external installations require at least that version. Reconfiguring Release after Debug now refreshes the nested toolchain and builds bundled dependencies in the intended mode; Meson Release builds disable debug assertions.
- The default VP9 encoder worker count is bounded by the filtered output height and CPU availability, avoiding excessive worker synchronization and memory on smaller frames. Explicit `FineTune` thread counts are unchanged.
- Buffered FFmpeg input copies directly from the reader's unread FIFO bytes, avoiding an intermediate extraction buffer while retaining reader caching, telemetry, seek, retry and error behavior.
- Demuxed and encoded packet payloads use bulk byte copies instead of appending one byte at a time through the Safe binary iterator overload, reducing CPU overhead on high-bitrate remuxes.
- Mixed remux/audio-encode jobs no longer query available system memory for every demuxed packet. RAM-based queue sizing is only evaluated for stages that actually buffer decoded video frames; bounded packet queue capacities are unchanged.
- Pipeline packet diagnostics skip payload hashes and string formatting when low-level logging is disabled. Worker thread names are assigned during setup instead of once per packet.

### Added

- Encoder capability and settings API:
	- Public, DLL-exported `EncoderInfo`, `EncoderSetting`, `EncoderOption` and `EncoderOptionType`. `Codec::Encoders(Features)` lists the available encoder implementations that preserve the requested features, in the same preference order the pipeline uses, so `Encoders(need)[0]` is the implementation chosen by default. Each entry reports its name, description, features, which settings it supports (`CRF`, `BitRate`, `MaxBitRate`, `Preset`, `Tune`, `Params`) and the FFmpeg option behind each one. `EncoderInfo::Option()` describes an FFmpeg option (type, range, default and named choices) so applications can validate input before starting a job.
	- `Track::CRF()` takes a `double`. Video encoders with a floating-point quality option (x264, x265, NVENC `cq`) accept fractional values; encoders whose option is an integer (SVT-AV1, QSV, VAAPI) fail instead of rounding silently. Non-finite values fail.
	- Audio quality-based VBR through `Track::CRF()` for Vorbis (-1..10) and LAME MP3 (0..9). Audio `CRF` and `BitRate` are mutually exclusive.
	- Track settings are never dropped silently: `CRF`, `BitRate`, `MaxBitRate`, `Preset` and `Tune` fail the job when the track type or the selected encoder cannot apply them. `MaxBitRate` applies to video and audio; audio forwards `CRF` and `FineTune`, subtitles forward `FineTune`.
	- `FineTune` keys for encoders with a packed private option (`x264-params`, `x265-params`, `svtav1-params`, ...) are packed into it. Unknown keys fail the job when the encoder opens, including keys inside packed options that the FFmpeg wrapper would otherwise only warn about. The check reads the encoder's own log output, so it works with bundled and system FFmpeg alike. Passing the packed option itself as a key fails.
	- Without an explicit bitrate, audio encoders use their own defaults (for example Opus 64 kb/s per stream plus 32 kb/s per coupled stream, Vorbis quality 3). The source bitrate is never inherited, so a 1.5 Mb/s DTS track does not become a 1.5 Mb/s Opus target.
	- Video encoders require the bit depth of the first frame they receive (after filters): `TenBit`/`TwelveBit` join the required features, so automatic selection skips 8-bit-only encoders and a pinned one fails with a clear bit-depth error. Public `Format` accepts a `Property::PixelFormat`.
	- ASS, SSA and TTML subtitle encoders receive packed events (`ReadOrder,Layer,Style,...,Text`), so encoded Matroska ASS tracks keep valid cues.
- Codec queries:
	- Public, DLL-exported `Codec::SubtitleKind()` returns an optional `Text`, `Bitmap` or `Unknown` classification from FFmpeg codec descriptors, independently of encoder/decoder availability. Non-subtitle codecs return an empty optional; binary-packed text such as `mov_text` remains `Text`.
	- Public, DLL-exported `Codec::HasAccess(Access, Features)` checks whether an available encoder or decoder preserves all requested features. Read and Write are checked independently against private implementation tables and actual FFmpeg implementation availability. Encoder queries share the pipeline selector, so an H.265 build with only Kvazaar does not appear HDR10- or Dolby Vision-capable. An empty feature mask matches the generic access query.
	- Registry access mirrors what the pipeline can actually do. Codec `Read` requires an FFmpeg decoder and `Write` requires an encoder row the pipeline selector can open; codecs FFmpeg can only encode outside the pipeline tables (for example DTS) are not advertised as writable. Container `Write` requires a file-capable muxer resolved the same way the Plan resolves it, and `Container::Allows()` only lists codecs that muxer accepts at normal compliance (MP4 rejects VP8 and WebVTT, Matroska rejects TTML and 3GPP Timed Text).
	- Encoder feature tables audited against upstream FFmpeg (n9.0.2) for software (x264, x265, libaom-av1, libvpx, libvpx-vp9, SVT-AV1, AAC) and hardware (NVENC, QSV, VAAPI, VideoToolbox) encoders. With `EnforceFeatures` disabled, first-frame HDR needs only consider the preferred encoder row.
	- Matroska's compatibility catalog includes its native video codecs, including H.264, H.265, H.266, AV1, VP8, VP9 and FFV1.
- HDR and Dolby Vision:
	- Dolby Vision profile 7 sources (base layer + enhancement layer) can be transcoded. The RPU is rewritten as single-layer the same way `dovi_tool` mode 2 does: residual disabled, NLQ parameters dropped, identity reshaping for FEL and profile 8.1 colour coefficients; all dynamic metadata is kept. Output is profile 8.1 for HEVC and 10.1 for AV1. Remux copies all layers unchanged.
	- AV1 encodes carry HDR10+ (SMPTE ST 2094-40) dynamic metadata as an ITU-T T.35 metadata OBU after the temporal delimiter and sequence header, matching the HEVC SEI path. libaom-av1, which writes the OBU itself, is left untouched.
	- MP4 outputs write the Dolby Vision configuration box (`dvcC`/`dvvC`). Muxer compliance is relaxed only for outputs that carry a DOVI configuration.
	- Video encodes preserve the source chroma sample location (e.g. `topleft` in HDR10 and Dolby Vision masters).
	- Watermark opacity is applied in perceptual space (PQ for HDR, 2.4 gamma for SDR).
- Metadata, chapters and dispositions:
	- Chapters are read at open and copied to the output. Public, DLL-exported `Metadata::Chapter` (start, end and optional title on the source timeline) and `Metadata::File::Chapters()` expose them.
	- Public, DLL-exported `Metadata::File::StartTime()` returns the container start time (0 when unknown).
	- Public, DLL-exported `Pipeline::Muxer::Disposition(int)` getter and setter, alongside `Language` and `Title`. Streams without an explicit disposition keep the container policy's automatic default-track selection.
	- Transcoder outputs inherit each source stream's language, title and disposition (default, forced, hearing impaired, commentary, ...) for encoded and remuxed tracks. Per-track language and title overrides apply independently to each output.
	- Repeated `Transcoder::Video()`, `Audio()` and `Subtitle()` mappings create independent outputs from the same source stream. Keep an original bitstream by remux while also encoding a compatibility track (for example DTS-HD MA plus E-AC3), encode several variants with separate settings and filters, or create multiple remux copies. Each branch receives the complete input; metadata overrides, analytics and settled encoder callbacks identify their own output slot. Manual pipelines can select an explicit remux output slot with `Remuxer(logger, in, out)`.
	- Encode and remux copy the source title, artist, album, album artist, composer, genre, comment, copyright, date, track and disc numbers to supported destination metadata. The output's `creation_time` is the encode time (UTC), written as Matroska `DateUTC` and the MP4 header creation time. Supported encoder/application fields are branded `StormByte-Multimedia <version>` after muxer initialization; backend technical vendor fields such as the MP3 Xing/LAME identifier are kept.
	- `File::Metadata()` falls back to stream comments for missing fields in single-audio files, so OpusTags and Vorbis comments are readable through the typed API. Container tags take precedence.
- Timeline and job control:
	- Encoded video and audio keep the source timeline, including negative B-frame DTS and audio encoder priming. MP4 output rebases the timeline to the source start time, as the FFmpeg CLI does, so priming is trimmed by the edit list; chapters follow. Matroska keeps the source timeline and signals priming with `CodecDelay`.
	- Remuxed packets without timestamps (laced Matroska audio such as TrueHD) are given PTS and DTS by the muxer. Equal consecutive DTS are kept where the output format allows them (`AVFMT_TS_NONSTRICT`), and a filled-in DTS never exceeds the next decode slot.
	- `Transcoder::Pause()` halts every pipeline stage at a shared gate; `Resume()` releases it and `Cancel()` ends a paused job immediately. A plan built while the job is paused starts held.
	- Duration calculation honours pause, resume and cancellation, including cancellation while paused and scans of readers with an unknown size. Interrupted scans rewind the input buffer and are not cached as completed durations, so they can be retried.
	- Progress uses a positive caller-supplied duration first, then the container's duration estimate, and scans the full source only when neither is usable. Transcoding without a supplied duration avoids a full pre-scan when the container already reports one. `File::DurationHint()` reads the available duration without scanning; explicit `File::Duration()` queries retain their scan and cache behavior.
	- Muxed packets are interleaved by timeline, not arrival order: the container holds packets per track and writes the oldest once every audio and video track has one queued, keeping audio and video together despite encoder lookahead (for example SVT-AV1 at 4K). Subtitles never gate, and a track silent for more than 60 s of timeline stops gating. The demuxer park follows the Plan's ceiling, so remuxed tracks cannot run ahead of a slow encode.
	- `Progress::Main` is the real transcode percent: it follows the muxer's written position and is exactly 100 once the trailer is written. Measure and analytics never contribute to it; `All` keeps the weighted sum of every mounted phase. `MainComplete` marks completion of the main phase.
	- Two-pass filters (for example loudnorm) switch from measuring to processing on the first frame of the second read, not when the demuxer reaches EOF. Frames still parked in the demuxer, queued in the decoder or held by slower upstream filters are measured before processing starts, so audio is neither shifted nor duplicated.
	- Two-pass measurement reaches only the decoder branches that need it, leaving sibling remux and one-pass outputs untouched until processing. Source rewind keeps FFmpeg's AVIO buffer synchronized with the reader, avoiding duplicated buffered packets on the second pass.
	- Cancellation preserves analytics-stage lifetimes through teardown. SVT-AV1 encoders receive EOS before teardown even when cancellation skips the normal pipeline flush. Pending packets are discarded if needed to accept EOS; the codec's close routine still owns draining and releasing its resources.
	- Pipeline threads format and parse numbers with the "C" locale, independently of the host application's locale.
	- Pipeline logging keeps a separate Multimedia scope for each application logger. Duration scanning and encoding retain their job's destination, and scoped stage loggers keep their sibling component paths.
	- Opus encodes of 3–8 channel sources with a non-Vorbis channel order (e.g. 5.1(side)) are converted to the matching Vorbis order with the resampler; channel content is unchanged.
- Build and release:
	- `ENABLE_PGO` and `ENABLE_LTO`. Profile-guided optimization trains in `pgo-instr` and installs this build; link-time optimization follows `ENABLE_LTO` (default ON) for every build type. Release builds append `-O2` / `/O2` and the CPU baseline only when the caller did not set flags (`-stdlib=` alone does not count), and never pass `/fp:fast`. Windows Release uses `/arch:AVX`.
	- `THIRD-PARTY` and the extra `COPYING.*` texts for components compiled into the shared library. Release archives are built with every media dependency `BUNDLED`, `WITH_GPL=OFF` and `WITH_NONFREE=OFF`. Linux ships `libstdc++` and `libc++` archives, macOS ships Apple Clang `macos-arm64`, Windows has no runtime suffix.
	- Requires [StormByte Base](https://github.com/StormByte-Suite/StormByte/releases/tag/2.2.1) 2.2.1, [StormByte Buffer](https://github.com/StormByte-Suite/StormByte-Buffer/releases/tag/2.0.4) 2.0.4, [StormByte Logger](https://github.com/StormByte-Suite/StormByte-Logger/releases/tag/2.0.4) 2.0.4 and [StormByte System](https://github.com/StormByte-Suite/StormByte-System/releases/tag/2.1.1) 2.1.1, each as a release archive linked with `BACKEND=binary`. BuildMaster is >= 2.1.3.
	- Multimedia exceptions, logs, filter graphs, durations and reports format through `Safe::String::ReplaceToken`. Exception paths are segments: `StormByte.Multimedia`, then `File`, `Codec`, `Plan`, `AV`, `AV.Decoder` and `OCR`.
	- Bundled dependencies build with Clang, clang-cl, GCC, MSVC and Apple Clang, with LTO and PGO. Bundled static FFmpeg archives are linked directly (Linux wraps them in a rescan group). CI builds with `ENABLE_LTO=ON` and `ENABLE_TEST=ON` and runs ctest.
	- Shared Multimedia builds keep private FFmpeg and codec archives out of test executable link interfaces. Tests that call FFmpeg directly share one test library; the OCR model test declares its private OCR dependencies explicitly. Static Multimedia builds retain their transitive implementation dependencies.
	- Bundled zlib follows the requested FFmpeg library type. Windows static builds link the static zlib archive without introducing a runtime `z.dll` dependency.

- Media inspection and processing API:
	- Add codec/container registries with names, aliases, extensions, operations and compatibility data. `File` inspects streams, languages, titles, attachments, duration, audio layouts and video properties, including HDR10 and signaled HDR10-like metadata.
	- Add owned `Plan` inputs/outputs and asynchronous `Demuxer`, `Decoder`, `Remuxer`, `Encoder` and `Muxer` stages. `Transcoder` provides stream mapping, remux or encode selection, quality and metadata controls, attachment filtering, lifecycle hooks, pause/resume/cancel and reports.
	- Add generic libavformat muxing for registered single-file destinations, with Matroska, WebM and MOV/MP4 policies selected from the actual output path. Preserve per-track packet order, source language/title by default and valid signed timestamps; truncate destinations before replacement. Formats requiring multiple output files remain outside the buffered-writer workflow.
	- Add audio/video frame filters, packet filters, two-pass processing and independent analytics routes. VMAF reports per-track mean/minimum scores and scored-frame counts; regional Degrain is explicitly experimental and heuristic, not motion-compensated restoration.
	- Add bitmap subtitle OCR through Tesseract, including language-aware PGS-to-SubRip conversion with bundled or system OCR language models. Attachment inclusion is explicit; attachments are dropped unless requested.
	- Select language models independently of the OCR engine through `WITH_TESSDATA=BUNDLED/SYSTEM`. Bundle selected `tessdata_best` LSTM models for European and major Asian subtitle languages plus Arabic, Hebrew, Turkish and Persian, with base identifiers maintained in the independent tessdata component's CMake configuration and vertical variants included automatically. Load system models directly from the discovered directory without embedding them; accept partial installations and reject absent requested languages at runtime without fallback.
	- Load secondary Tesseract language models, including vertical variants requested by the primary model, from the embedded catalog rather than the filesystem. Resolve model paths with Unix or Windows separators and retain exact-language selection without fallback.
	- Keep bitmap subtitle OCR in raw pixels from FFmpeg decoding through grayscale input and bundled Tesseract's internal image storage. Add white image margins for tightly cropped glyphs, including Japanese subtitle recognition. Disable bundled Tesseract's TIFF-backed diagnostic fonts and PNG image serialization so Leptonica does not require external image codecs for this workflow.
	- Add automatic supported-layout adaptation for 7.1-to-5.1 AC-3/E-AC3 encoding. MP3 encoding with more than two input channels requires an explicit downmix.
	- Add progress snapshots and retained stage/job telemetry for media counts, operation timing, waits and sampled process RSS.
	- Add `Property::Space::IPTC2` for FFmpeg's IPT-PQ-C2 matrix coefficient and Dolby Vision Profile 5 signaling.
	- Add bundled Kvazaar and OpenH264 encoder entries while retaining x265/x264 preference where configured.
- Add bundled NVIDIA codec headers `n13.1.15.0` and enable H.264, HEVC and AV1 NVENC in bundled Linux/Windows builds without requiring the CUDA Toolkit at compile time. Enable FFmpeg's dynamic CUDA driver device support; keep NVDEC and CUVID disabled in Multimedia. Advertise only verified capabilities: HEVC/AV1 10-bit and static HDR10, with no HDR10+ or Dolby Vision claims and no H.264 10-bit claim.
- Add design-resolution scaling to Watermark. Empty keeps authored size; one zero axis follows the frame's corresponding dimension, and `0x0` disables scaling. Anchor margins scale uniformly while absolute points remain destination pixels. Preserve source pixels and straight alpha; alter only the logo rectangle, keep fully transparent pixels untouched, and map SDR white to 203 cd/m² for PQ/HLG without retagging the frame.
- Add exact video-input negotiation after selecting the feature-compatible encoder. Preserve supported CPU formats and shared pixel buffers; when necessary, repack only little-endian `yuv420p10le`/`p010le` without changing samples, depth, chroma, color, geometry, timing or native/wrapper HDR and Dolby Vision metadata. Retain prepared frames across `EAGAIN`, reuse compatible hardware pools or perform exact uploads/downloads when the encoder advertises frames-context support. Unsupported representations and devices fail explicitly without lossy conversion or software fallback.
- Add `Drop`, `EmitFrame` and `EmitGraph` for custom buffering frame filters while keeping `Save` as a one-for-one replacement. Graph adapters expose non-closing `Receive`; native frames expose their timestamp timebase.

- Add the manual pipeline Plan API and lifecycle:
	- `Plan` is noncopyable/nonmovable and retained through `Safe::Shared<Plan>`. Configuration, `Check()` and `Tracks()` are public; snapshot/container/location/path accessors are private. State, error and I/O telemetry remain observable, with no public state setter.
	- Add shared `Created -> Running -> Finished` state with terminal `Failed`, first-failure preservation and no failure after `Finished`. Constructors still start workers; configure and wire the graph, then close filters before binding the Plan to publish `Running`. Finish only after all stages and analytics complete.
	- Require stages to outlive execution, propagation and notifications; stop peers before joins and serialize state publication with teardown.
	- Accept registered `const Container&` overrides for Plan and Transcoder, independent of the output suffix. The Plan borrows the registry identity, which must outlive it.
- Select muxers from the output path through FFmpeg's format support, with explicit policies for Matroska, WebM and MOV/MP4 and clear failures for unsupported combinations.
- Keep optional codec, HDR/Dolby Vision and Japanese OCR cases registered across dependency/license configurations. Skip missing write support or unavailable pinned implementations; skip bundled FDK-AAC cases before pipeline startup when nonfree support is disabled. Run Japanese OCR recognition checks with both bundled and system OCR; FDK-AAC availability is optional.
- Exclude GPL-dependent filters from compilation and header installation when `WITH_GPL=OFF`; Rubberband and VagueDenoiser require GPL. The current filter set has no nonfree-dependent filters; keep the independent Hqdn3d implementation available without GPL.

- Build and dependency consistency:
	- Enable zimg's architecture-specific dispatch, including x86 AVX512 variants and ARM NEON. Explicitly request bundled SIMD implementations and runtime CPU selection where supported, require standalone FFmpeg x86 assembly, and keep higher instruction sets confined to specialized kernels, including per-file ISA options for MSVC and clang-cl on Windows. Disable Opus fuzzing instrumentation and optimized-versus-C comparison checks in bundled builds.
	- Link video-content tests against the bundled FFmpeg pack when available, including platform dependencies such as Windows BCrypt. Link plugin archives through normal symbol extraction rather than whole-archive forcing, preserving registered FFmpeg components while avoiding duplicate Vorbis objects and Windows import descriptors.
	- Compile bundled consumers against matching source-checkout headers for FFmpeg, VMAF, zimg, libebur128, Tesseract, Leptonica, tessdata, StormByte Buffer and pthread-Win32. Prepend these include paths before dependency installation only for bundled builds; leave system selection unchanged.
	- Align `WITH_VMAF` with `WITH_FFMPEG` before dependency selection and report cache overrides, preventing mixed bundled/system ABIs. Disable IPO for all x265 bit-depth variants; keep x264 outside GCC LTO to preserve stack realignment for dependent SIMD code.
	- Use default pthread attributes for bundled Kvazaar workers on MSVC.
- VMAF and media metadata:
	- Compile bundled VMAF against headers matching its library. Cover 8-bit/10-bit allocation, pool, read, flush and scoring APIs for both dependency modes.
	- Treat VMAF picture preparation, read, flush and score-pooling errors as terminal; stop draining after failure and report runtime version and picture diagnostics. Allow muxer encoder-readiness waits to finish when input reaches EOF.
	- Preserve native demuxed packet properties for ordinary and look decoders; detect native decoded HDR10+ in `File`. Preserve buffered raw-stream packets when restoring metadata without timestamp seeking, and rewind before opening demux input.
	- Require HDR10+ when selecting an HDR-preserving encoder for HDR10+ input. Declare libaom's native AV1 HDR10+ path and the container-conditional libvpx/native VP9 Matroska side-data path without claiming VP9 bitstream support. Add a fixed 48-frame fixture and per-frame T.35, timing, static HDR and HEVC -> AV1 -> HEVC round-trip checks, including native decoding of final elementary HEVC without container metadata; require all 48 canonical payloads and exact color/static metadata without packet-level HDR10+ injection.
	- Declare static HDR10 signaling/preservation for libaom AV1 and HDR10 signaling for SVT-AV1. Preserve replacement-frame HDR/Dolby Vision metadata without overwriting recalculated HDR10+ or duplicating DOVI entries; initialize look-decoder Dolby Vision from effective packet parameters, not stale source HEVC profile. Check AV1 profile 10 metadata without requiring HEVC-format raw RPU buffers, and allow only AV1 representation quantization during HEVC-to-AV1 static metadata comparisons.
	- Classify Dolby Vision Profile 5 IPT-C2/PQ separately from HDR10; HDR10 heuristics require a BT.2020 NCL/CL matrix as well as BT.2020 primaries and PQ transfer.
- Muxing, codecs and packet flow:
	- Implement buffered AVIO backpressure handling: preserve temporary reader unavailability as EAGAIN rather than EOF and rearm retained AVIO EAGAIN before the next packet read. Flush pending writer bytes and split oversized output blocks within the callback without loss or duplication, while preserving terminal I/O errors.
	- Keep remux input indices separate from encoder output indices during reservation/routing; respect reservation failures before publishing connections. Preserve packet properties and side data, including late libaom AV1 extradata and audio skip samples, by copying after payload allocation. Clone remux codec parameters after short sources reach EOF so subtitle-only outputs can write headers.
	- Prepare subtitle encoders during mux reservation so real codec parameters/extradata exist before the first cue, without substituting unopened encoders with SubRip at flush time. Preserve audio/video decoder errors, support delayed subtitle tracks, and supply MOV timed-text encoders with ASS rectangles while retaining cue timing.
	- Adapt JPEG/PNG/BMP attachments to MOV/MP4 cover-art packets, retain Matroska serialization and existing `File` classification, and reject unsupported MP4 attachments. Implement Watermark setup for path and binary overlays.
	- Prevent Demuxer setup from missing a bound Plan; allow decoder initialization after short-source EOF while context and queued packets remain available. Create planned per-track hopper connections before generic transfer, reserve manual encoder mux streams through typed `Encoder >> Muxer`, propagate errors at mux close, and apply interleave limits consistently to MP4 and generic muxers.
	- Honor explicit decoder pins from Transcoder and manual Plans; missing or mismatched implementations fail rather than falling back. Format implementation labels and encoder/muxer errors as text; require an initialized private opened-encoder result.
	- Normalize unspecified PCM input/output layouts consistently with libswresample without mutating source samples; retry audio-frame and EOF submission after receives that consume input without producing packets. Peek packet payloads without advancing FIFO cursors so `EAGAIN` retries resubmit original data.
	- Retry video decoder EOF submission after draining pending frames on `EAGAIN`. Preserve remuxed average frame rate so Matroska retains source `DefaultDuration`.
- Pipeline lifecycle and filter correctness:
	- Create typed connections before first transfer, propagate terminal stage failures even when filters are idle, abort shared hoppers on cancellation/failure to wake blocked producers, and cancel peers before joins. Discard parked demux packets on failure but retain ordered normal EOF draining; final demux destruction joins feeders without accessing retired owner synchronization.
	- Install route audit consumers before producers, synchronize clone registration with emission/EOF, propagate EOF to late clone destinations, and apply route capacities after wiring so queues remain bounded. Destroying a filter graph cancels endpoints, filters and look decoders before joining workers.
	- Keep frame metadata compatible with transformed colorimetry: inherit unspecified tags for pixel-only replacements, let explicit output tags win, and retain/restore HDR10/HDR10+ only for compatible output and Dolby Vision only while source color encoding remains unchanged. Remove incompatible native/wrapper metadata and attachments so encoders cannot restore stale tags; keep SDR color signaling even on encoders without HDR support.
	- Return genuinely empty `AVFrame`s on graph `EAGAIN`/EOF; consume retained inputs instead of passing them through; drain all available outputs and emit delayed EOF frames with retained input lineage. Carry decoder/source/sink timebases and end timestamps through graph processing while preserving output timing and unique parts.
	- Use valid BM3D block size. Resolve Decimate cadence from stream metadata or a timestamp/duration first pass without caller FPS, and propagate the negotiated output cadence. Initialize delayed Yadif/Bwdif frames as empty and emit buffered output at EOF.
	- Translate FFmpeg chroma-position enums to zimg values and include input range, matrix, transfer, primaries and chroma position in cached-conversion keys. Use reusable per-filter `AVFrame::ScaleContext` caches, released during ordinary teardown, and explicit contexts for direct repeated scaling.
	- Reuse rolling integer patch sums in NlMeans without changing search, borders, strength, weights, rounding or thread count. Preserve Degrain's documented heuristic limitations.
	- Patch FFmpeg's MOV/MP4 track-name reader to accept raw UTF-8 and avoid false UDTA length warnings; system FFmpeg is unchanged. Drop remaining HEVC slices when a picture's first slice is skipped to avoid stale reference-list errors in frame-threaded decode.
	- Cover filter output properties, bounded EOF/sample conservation, FPS frame counts/timestamps, zimg cache comparisons and SDR color tags. Verify TTML/MP4 support and explicit TTML/Matroska rejection.
	- Keep optional Rubberband/VagueDenoiser tests free of omitted class references and use VP9 instead of GPL-only x264 for general filter tests when GPL/nonfree features are disabled.

- Register CTest cases by build/dependency/license configuration, with category-specific executables sharing compiled helpers and bounded waits. Cover registries, `File`, facade/manual pipelines, remux/transcode, attachments, HDR, OCR, analytics, codec combinations, filters and invalid input/configuration.
- Cover audio/video implementation selection and roundtrips, decoder pins, short subtitle tracks, generic and MP4 mux policies, track order/language, aliases, mixed remux/encode, image cover-art roundtrips, unsupported attachments and audio-layout adaptation.
- Cover repeated source mappings with remux/encode in either order, multiple encodes or remux copies, nonzero source indices, independent metadata and downmix filters, one or several two-pass branches, complete packet/sample delivery and separate per-output frame-count/VMAF analytics.
- Check VP9/HEVC remux analytics against all 48 fixture frames; cover HDR10/HDR10+ metadata across software and available hardware encoders, Dolby Vision transforms, OCR and exact fixture provenance.
- Hardware tests preflight device/profile availability. Skip proven absent devices or unsupported backend capability, but keep invalid formats, allocation failures and generic encoder failures as failures. Test VAAPI SDR HEVC Main independently of Main10.
- Exercise Watermark from both path and `#embed` bytes; `File` verifies generated streams while visual appearance remains a manual check. Tests use Multimedia APIs in-process, do not invoke external FFmpeg programs, and document synthetic fixture/font provenance separately.
- Include synthetic-noise MP3 and Opus fixtures with placeholder music tags, documented authoring commands and checksums.

[1.0.0]: https://github.com/StormByte-Suite/StormByte-Multimedia/releases/tag/1.0.0
