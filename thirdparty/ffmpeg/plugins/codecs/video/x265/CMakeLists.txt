plugin_require(WITH_GPL "libx265=disabled libx265_encoder=disabled")

set(X265_SRC_DIR "${CMAKE_CURRENT_LIST_DIR}/src")

set(X265_NASM "")
set(X265_NASM_PIC "")
if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|amd64|i[3-6]86|x86)$")
	set(X265_NASM "CMAKE_ASM_NASM_FLAGS=-w-pp-macro-params-legacy")
	set(X265_NASM_PIC "CMAKE_ASM_NASM_FLAGS=-DPIC -w-pp-macro-params-legacy")
endif()

set(X265_CET ON)
if(APPLE)
	set(X265_CET OFF)
endif()

set(X265_COMMON
	ENABLE_CET=${X265_CET}
	ENABLE_PIC=ON
	ENABLE_SVT_HEVC=OFF
	ENABLE_LIBVMAF=OFF
	ENABLE_LIBNUMA=OFF
	GIT_ARCHETYPE=1
	ENABLE_CLI=OFF
	"LIB_INSTALL_DIR=${CMAKE_INSTALL_LIBDIR}"
)
if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|amd64|i[3-6]86|x86|aarch64|arm64|ARM64|arm|armv[0-9].*)$")
	list(APPEND X265_COMMON ENABLE_ASSEMBLY=ON)
endif()
if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64|ARM64)$")
	list(APPEND X265_COMMON ENABLE_NEON=ON ENABLE_NEON_DOTPROD=ON ENABLE_NEON_I8MM=ON
		ENABLE_SVE=ON ENABLE_SVE2=ON ENABLE_SVE2_BITPERM=ON)
endif()

set(X265_LIB12 "${CMAKE_CURRENT_BINARY_DIR}/bm/x265-12bit/libx265.a")
if(WIN32)
	set(X265_LIB12 "${CMAKE_CURRENT_BINARY_DIR}/bm/x265-12bit/x265.lib")
endif()

set(X265_OPT_12
	${X265_COMMON}
	ENABLE_SHARED=OFF
	HIGH_BIT_DEPTH=ON
	MAIN12=ON
	EXPORT_C_API=OFF
)
if(X265_NASM)
	list(APPEND X265_OPT_12 "${X265_NASM}")
endif()

set(X265_OPT_10
	${X265_COMMON}
	ENABLE_SHARED=OFF
	ENABLE_HDR10_PLUS=ON
	HIGH_BIT_DEPTH=ON
	MAIN12=OFF
	EXPORT_C_API=OFF
)
if(X265_NASM)
	list(APPEND X265_OPT_10 "${X265_NASM}")
endif()

if(FFMPEG_BUNDLED_TYPE STREQUAL "shared")
	set(X265_8_SHARED ON)
else()
	set(X265_8_SHARED OFF)
endif()

set(X265_OPT_8
	${X265_COMMON}
	"ENABLE_SHARED=${X265_8_SHARED}"
	HIGH_BIT_DEPTH=OFF
	EXPORT_C_API=ON
	LINKED_10BIT=ON
	LINKED_12BIT=ON
	"EXTRA_LIB=${X265_LIB12}"
	"EXTRA_LINK_FLAGS=-L${CMAKE_CURRENT_BINARY_DIR}/bm/x265-12bit -L${CMAKE_CURRENT_BINARY_DIR}/bm/x265-10bit"
)
if(X265_NASM_PIC)
	list(APPEND X265_OPT_8 "${X265_NASM_PIC}")
endif()

# The multilib variants define x265_analysis_distortion_data differently
# (notably sse_t* ctuDistortion). Combining their IR violates the ODR, as
# diagnosed by GCC LTO. Keep all bit depths outside IPO on every compiler;
# native optimization and assembly remain enabled.
set(X265_PATCHES
	"${CMAKE_CURRENT_LIST_DIR}/0001-json11-cstdint.patch"
	"${CMAKE_CURRENT_LIST_DIR}/0002-respect-archive-version.patch"
	"${CMAKE_CURRENT_LIST_DIR}/0003-nal-skip-empty-buffer-copy.patch"
	"${CMAKE_CURRENT_LIST_DIR}/0004-bitstream-avoid-full-width-shift.patch"
	"${CMAKE_CURRENT_LIST_DIR}/0005-lookahead-guard-temporal-estimator-access.patch"
	"${CMAKE_CURRENT_LIST_DIR}/0006-mv-scale-signed-vectors-with-multiplication.patch"
	"${CMAKE_CURRENT_LIST_DIR}/0007-ratecontrol-skip-disabled-amortization-division.patch"
	"${CMAKE_CURRENT_LIST_DIR}/0008-quant-guard-final-coefficient-group-shift.patch"
	"${CMAKE_CURRENT_LIST_DIR}/0009-motion-decode-diamond-directions-without-overflow.patch"
	"${CMAKE_CURRENT_LIST_DIR}/0010-frame-release-owned-dolby-vision-rpu.patch"
	"${CMAKE_CURRENT_LIST_DIR}/0011-performance-do-not-low-priority-for-threads.patch"
)
set(X265_12_OPTSTR "SOURCE=source;NOINSTALL;IPO=off;GIT={RESET;PATCH={${X265_PATCHES}};TITLE=x265 compatibility}")
set(X265_10_OPTSTR "SOURCE=source;NOINSTALL;IPO=off")
set(X265_8_OPTSTR "SOURCE=source;IPO=off")
if(FFMPEG_BUNDLED_TYPE STREQUAL "static")
	set(X265_8_OPTSTR "${X265_8_OPTSTR};REPACK")
endif()

buildmaster_group(ff-x265 "X265")

buildmaster_component(
	x265-12bit
	"X265 codec (12-bit)"
	"${X265_SRC_DIR}"
	"${X265_OPT_12}"
	static
	"x265"
	"${X265_12_OPTSTR}"
)
buildmaster_component(
	x265-10bit
	"X265 codec (10-bit)"
	"${X265_SRC_DIR}"
	"${X265_OPT_10}"
	static
	"x265"
	"${X265_10_OPTSTR}"
)
buildmaster_component(
	x265
	"X265 codec"
	"${X265_SRC_DIR}"
	"${X265_OPT_8}"
	"${FFMPEG_BUNDLED_TYPE}"
	"x265"
	"${X265_8_OPTSTR}"
)

buildmaster_depend(x265 x265-12bit)
buildmaster_depend(x265 x265-10bit)

buildmaster_group_add(ff-x265 x265-12bit x265-10bit x265)
buildmaster_group_add(ff-video ff-x265)
register_plugin(x265 "libx265=enabled libx265_encoder=enabled")
