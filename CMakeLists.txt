if(APPLE)
	# needed for https://gitlab.kitware.com/cmake/cmake/-/commit/7b99c42e57b11afe818827ac537ca020c020addd
	cmake_minimum_required(VERSION 3.29)
else()
	cmake_minimum_required(VERSION 3.27)
endif()
set(CMAKE_CONFIGURATION_TYPES Asan Debug Release RelWithDebInfo Coverage CACHE STRING INTERNAL FORCE)
project (ZeldaClassic HOMEPAGE_URL "https://www.zquestclassic.com")

# CMake 4 rejects dependencies whose cmake_minimum_required is below 3.5
# (allegro_legacy, gme, websocketpp). This raises their policy floor to 3.5;
# it never lowers anything, and older CMake ignores the variable entirely.
if(NOT DEFINED CMAKE_POLICY_VERSION_MINIMUM)
	set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
endif()

if(UNIX AND NOT APPLE)
	set(LINUX TRUE)
endif()

# The BSDs keep third-party packages outside the compiler's default search paths. Add them the
# way CFLAGS/LDFLAGS would, so the configure-time checks of dependencies (for example Allegro
# looking for Xcursor) can find those libraries too.
if(CMAKE_SYSTEM_NAME MATCHES "FreeBSD|DragonFly|NetBSD|OpenBSD")
	set(IS_BSD TRUE)
	if(CMAKE_SYSTEM_NAME STREQUAL "NetBSD")
		set(ZC_BSD_PREFIXES /usr/pkg /usr/X11R7)
	elseif(CMAKE_SYSTEM_NAME STREQUAL "OpenBSD")
		set(ZC_BSD_PREFIXES /usr/local /usr/X11R6)
	else()
		set(ZC_BSD_PREFIXES /usr/local)
	endif()
	foreach(prefix IN LISTS ZC_BSD_PREFIXES)
		if(IS_DIRECTORY "${prefix}/lib")
			list(APPEND CMAKE_PREFIX_PATH "${prefix}")
			string(APPEND CMAKE_C_FLAGS " -idirafter ${prefix}/include")
			string(APPEND CMAKE_CXX_FLAGS " -idirafter ${prefix}/include")
			foreach(kind EXE SHARED MODULE)
				string(APPEND CMAKE_${kind}_LINKER_FLAGS " -L${prefix}/lib")
				if(CMAKE_SYSTEM_NAME STREQUAL "NetBSD")
					# NetBSD's loader does not search the pkgsrc prefix by default.
					string(APPEND CMAKE_${kind}_LINKER_FLAGS " -Wl,-R${prefix}/lib")
				endif()
			endforeach()
		endif()
	endforeach()
endif()

set(CMAKE_MODULE_PATH "${CMAKE_MODULE_PATH};${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(FetchContent)
include(CodeCoverage)
include(CheckCXXCompilerFlag)

option(COPY_RESOURCES "Copy runtime resources to build folder, but only if they do not exist yet" ON)

set(USE_PCH FALSE CACHE BOOL "Use precompiled headers")
set(UNITY_BUILD FALSE CACHE BOOL "Unity build")
set(WANT_CCACHE TRUE CACHE BOOL "Use ccache as a compiler launcher, if installed")

if(WANT_CCACHE AND NOT MSVC)
	find_program(CCACHE_PROGRAM ccache)
	if(CCACHE_PROGRAM)
		set(CMAKE_C_COMPILER_LAUNCHER "${CCACHE_PROGRAM}")
		set(CMAKE_CXX_COMPILER_LAUNCHER "${CCACHE_PROGRAM}")
		message(STATUS "Using ccache: ${CCACHE_PROGRAM}")
	endif()
endif()
# ccache can't cache MSVC's default /Zi, where every compile writes into one shared
# .pdb. /Z7 keeps the debug info in each .obj instead; the linker still writes the
# final .pdb.
if(MSVC AND CMAKE_CXX_COMPILER_LAUNCHER MATCHES "ccache")
	set(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT "$<$<CONFIG:Debug,RelWithDebInfo>:Embedded>")
endif()
set(WANT_ZUPDATER TRUE CACHE BOOL "Build the zupdater target")
set(WANT_SENTRY FALSE CACHE BOOL "Include Sentry for crash dump handling")
set(WANT_WEBSOCKETS TRUE CACHE BOOL "Support websockets in zscript")
set(WANT_NFD TRUE CACHE BOOL "Include nativefiledialog")
set(WANT_FUZZ FALSE CACHE BOOL "Build zplayer with libFuzzer targets (ZC_FUZZ=<target> zplayer). Needs clang; see docs/fuzzing.md")
set(WANT_REPLAY_COVERAGE FALSE CACHE BOOL "Count which code regions run, for zplayer -replay-coverage-dir. Needs clang; see docs/replays.md")
set(WANT_GIT_HOOKS TRUE CACHE BOOL "Install git hooks")
set(WANT_ZC_TESTS TRUE CACHE BOOL "Build tests")
set(WANT_VENDORED_ZLIB TRUE CACHE BOOL "Build the vendored library at third_party/zlib")
set(WANT_VENDORED_LIBPNG TRUE CACHE BOOL "Build the vendored library at third_party/libpng")
set(WANT_VENDORED_DUMB TRUE CACHE BOOL "Build the vendored library at third_party/dumb")
set(WANT_VENDORED_LIBJPEG_TURBO TRUE CACHE BOOL "Build the vendored library at third_party/libjpeg-turbo")
set(WANT_VENDORED_JSON TRUE CACHE BOOL "Build the vendored library at third_party/json")
set(WANT_VENDORED_LIBOGG TRUE CACHE BOOL "Build the vendored library at third_party/libogg")
set(WANT_VENDORED_LIBVORBIS TRUE CACHE BOOL "Build the vendored library at third_party/libvorbis")
set(JIT_BACKEND "default" CACHE STRING "One of: default, x64, a64, wasm, none")
set(ZC_VERSION "" CACHE STRING "Version string")
set(ZC_OFFICIAL "" CACHE BOOL "Official build")
set(WANT_ERROR_CHECKING TRUE CACHE BOOL "")
set(RELEASE_PLATFORM "" CACHE STRING "Release platform. Ex: mac, linux, windows-x86, windows-x64")
set(RELEASE_CHANNEL "" CACHE STRING "Release channel. Used by updater to find new releases")
set(REPO "" CACHE STRING "GitHub org/repo")

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# The oldest compilers with the parts of C++23 that are used. docs/building.md
# should be kept in sync.
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
	if(CMAKE_CXX_COMPILER_VERSION VERSION_LESS 12)
		message(FATAL_ERROR "gcc ${CMAKE_CXX_COMPILER_VERSION} is too old. Must use at least gcc 12")
	endif()
elseif(CMAKE_CXX_COMPILER_ID STREQUAL "AppleClang")
	if(CMAKE_CXX_COMPILER_VERSION VERSION_LESS 15)
		message(FATAL_ERROR "Apple clang ${CMAKE_CXX_COMPILER_VERSION} is too old. Must use at least Xcode 15")
	endif()
elseif(CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
	# Older versions can't use std::expected from libstdc++.
	if(CMAKE_CXX_COMPILER_VERSION VERSION_LESS 19)
		message(FATAL_ERROR "clang ${CMAKE_CXX_COMPILER_VERSION} is too old. Must use at least clang 19")
	endif()
	# clang uses the newest libstdc++ that is installed, which may be older than
	# the one a new enough gcc comes with.
	include(CheckCXXSourceCompiles)
	check_cxx_source_compiles("
		#include <expected>
		int main() { std::expected<int, int> e = 0; return *e; }
	" ZC_HAS_STD_EXPECTED)
	if(NOT ZC_HAS_STD_EXPECTED)
		message(FATAL_ERROR "The C++ standard library is too old. With libstdc++, must use at least version 12 (on Ubuntu: libstdc++-12-dev)")
	endif()
elseif(CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
	if(CMAKE_CXX_COMPILER_VERSION VERSION_LESS 19.33)
		message(FATAL_ERROR "MSVC version ${CMAKE_CXX_COMPILER_VERSION} is too old. Must use at least Visual Studio 2022 version 17.3")
	endif()
endif()

if(ZC_OFFICIAL)
	if(NOT ZC_VERSION)
		message(FATAL_ERROR "Missing expected ZC_VERSION")
	endif()
	if(NOT RELEASE_CHANNEL)
		message(FATAL_ERROR "Missing expected RELEASE_CHANNEL")
	endif()
	if(NOT REPO)
		message(FATAL_ERROR "Missing expected REPO")
	endif()
endif()

# Prefer the environment `uv sync` makes (see CONTRIBUTING.md), which has the
# packages the scripts need.
find_program(PYTHON NAMES python3 python NAMES_PER_DIR REQUIRED
	HINTS "${CMAKE_CURRENT_SOURCE_DIR}/.venv/bin" "${CMAKE_CURRENT_SOURCE_DIR}/.venv/Scripts")

if(MSVC)
	set(CMAKE_CXX_FLAGS_ASAN "${CMAKE_CXX_FLAGS_DEBUG} /fsanitize=address /Zi" CACHE STRING "" FORCE)
	set(CMAKE_C_FLAGS_ASAN "${CMAKE_C_FLAGS_DEBUG} /fsanitize=address /Zi" CACHE STRING "" FORCE)
	set(CMAKE_EXE_LINKER_FLAGS_ASAN "${CMAKE_EXE_LINKER_FLAGS_DEBUG} /fsanitize=address /DEBUG" CACHE STRING "" FORCE)
	set(CMAKE_SHARED_LINKER_FLAGS_ASAN "${CMAKE_SHARED_LINKER_FLAGS_DEBUG} /fsanitize=address /DEBUG" CACHE STRING "" FORCE)
	set(CMAKE_MODULE_LINKER_FLAGS_ASAN "${CMAKE_MODULE_LINKER_FLAGS_DEBUG} /fsanitize=address /DEBUG" CACHE STRING "" FORCE)
else()
	# -fsanitize=bool aborts on loading a bool that isn't 0 or 1. ASan fills new heap memory with
	# 0xbe, so this catches reads of uninitialized bool members (unless the object was
	# value-initialized, which zero-fills it).
	# -O1 rather than Debug's -O0: the sanitizer still catches nearly everything (only
	# bad reads whose value is never used get optimized away), and the replay suite runs
	# several times faster, which is what makes replays under ASan reasonable.
	# Asserts stay on (no NDEBUG).
	set(CMAKE_CXX_FLAGS_ASAN "-O1 -g -fsanitize=address,bool -fno-sanitize-recover=bool -fno-omit-frame-pointer" CACHE STRING "" FORCE)
	set(CMAKE_C_FLAGS_ASAN "-O1 -g -fsanitize=address,bool -fno-sanitize-recover=bool -fno-omit-frame-pointer" CACHE STRING "" FORCE)
	set(CMAKE_EXE_LINKER_FLAGS_ASAN "${CMAKE_EXE_LINKER_FLAGS_DEBUG} -fsanitize=address,bool" CACHE STRING "" FORCE)
endif()

if(WANT_REPLAY_COVERAGE)
	if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang" OR MSVC)
		message(FATAL_ERROR "WANT_REPLAY_COVERAGE needs clang")
	endif()
	# A counter for every region of our code (a function body, a branch, a loop body),
	# which zplayer reads back itself (see replay_coverage_snapshot). Only the C++: the
	# vendored C libraries are not what a replay is chosen for. Unlike the Coverage
	# config this keeps the optimized flags of whichever config is built, so replays
	# play at about half speed instead of a tenth.
	add_compile_options("$<$<COMPILE_LANGUAGE:CXX>:-fprofile-instr-generate>")
	add_link_options(-fprofile-instr-generate)
	add_compile_definitions(ZC_REPLAY_COVERAGE)
endif()

if(WANT_FUZZ)
	if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang" OR MSVC)
		message(FATAL_ERROR "WANT_FUZZ needs clang (with libFuzzer, e.g. Homebrew llvm on macOS)")
	endif()
	# Coverage instrumentation for everything built from here on, vendored libraries
	# included, so the fuzzer can see into the music decoders too. zplayer links libFuzzer's
	# no-main runtime and enters it when the ZC_FUZZ env var names a target (src/zc/fuzz.cpp).
	add_compile_options(-fsanitize=fuzzer-no-link)
	add_link_options(-fsanitize=fuzzer-no-link)
	execute_process(
		COMMAND ${CMAKE_CXX_COMPILER} -print-resource-dir
		OUTPUT_VARIABLE CLANG_RESOURCE_DIR
		OUTPUT_STRIP_TRAILING_WHITESPACE)
	file(GLOB_RECURSE LIBFUZZER_NO_MAIN "${CLANG_RESOURCE_DIR}/lib/*fuzzer_no_main*.a")
	if(NOT LIBFUZZER_NO_MAIN)
		message(FATAL_ERROR "Could not find libFuzzer's no-main runtime under ${CLANG_RESOURCE_DIR}")
	endif()
	list(GET LIBFUZZER_NO_MAIN 0 LIBFUZZER_NO_MAIN)
	message(STATUS "libFuzzer: ${LIBFUZZER_NO_MAIN}")
endif()

if(WANT_GIT_HOOKS)
	if(IS_DIRECTORY "${CMAKE_SOURCE_DIR}/.git")
		if(UNIX)
			configure_file("${CMAKE_CURRENT_SOURCE_DIR}/cmake/commit-msg.in" "${CMAKE_SOURCE_DIR}/.git/commit-msg")
			configure_file("${CMAKE_CURRENT_SOURCE_DIR}/cmake/prepare-commit-msg.in" "${CMAKE_SOURCE_DIR}/.git/prepare-commit-msg")
			configure_file("${CMAKE_CURRENT_SOURCE_DIR}/cmake/pre-commit.in" "${CMAKE_SOURCE_DIR}/.git/pre-commit")
			file(
				COPY "${CMAKE_SOURCE_DIR}/.git/commit-msg"
				DESTINATION "${CMAKE_SOURCE_DIR}/.git/hooks"
				FILE_PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE
			)
			file(
				COPY "${CMAKE_SOURCE_DIR}/.git/prepare-commit-msg"
				DESTINATION "${CMAKE_SOURCE_DIR}/.git/hooks"
				FILE_PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE
			)
			file(
				COPY "${CMAKE_SOURCE_DIR}/.git/pre-commit"
				DESTINATION "${CMAKE_SOURCE_DIR}/.git/hooks"
				FILE_PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE
			)
		else()
			configure_file("${CMAKE_CURRENT_SOURCE_DIR}/cmake/commit-msg.in" "${CMAKE_SOURCE_DIR}/.git/hooks/commit-msg")
			configure_file("${CMAKE_CURRENT_SOURCE_DIR}/cmake/prepare-commit-msg.in" "${CMAKE_SOURCE_DIR}/.git/hooks/prepare-commit-msg")
			configure_file("${CMAKE_CURRENT_SOURCE_DIR}/cmake/pre-commit.in" "${CMAKE_SOURCE_DIR}/.git/hooks/pre-commit")
		endif()
	endif()
endif()

# This allows outputs to be run where they are by putting their libaries in
# the same folder. 
set (CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})
set (CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})

# Hide various test-related targets created by GME cmake so they
# don't clutter up the Solution file. https://gitlab.kitware.com/cmake/cmake/-/issues/21730
set_property(GLOBAL PROPERTY CTEST_TARGETS_ADDED 1)

set(BUILD_TESTING OFF CACHE BOOL "")

if(LINUX)
	# https://stackoverflow.com/a/71321163/2788187
	SET(CMAKE_BUILD_RPATH_USE_ORIGIN TRUE)

	# Don't re-export symbols from vendored static libraries (libpng, libjpeg,
	# zlib, vorbis, ...) in our shared libraries. Without this, system libraries
	# loaded into the process later (e.g. GTK/gdk-pixbuf when a native file
	# dialog opens) can bind their libpng/libjpeg/zlib calls to our vendored
	# copies, which crashes on some distros.
	# Skipped for Asan builds: the statically-linked sanitizer runtime's
	# malloc/free interceptors must remain exported so shared libraries bind
	# to them. Skipped for Emscripten (LINUX is set for it above, but wasm-ld
	# doesn't support the flag).
	if(NOT EMSCRIPTEN)
		add_link_options("$<$<NOT:$<CONFIG:Asan>>:-Wl,--exclude-libs,ALL>")

		# Emit GNU build-ids: upstream clang doesn't by default (distro
		# compilers patch it in). Without one, crashpad and sentry-cli fall
		# back to hashing file bytes for the debug id, and cpack's
		# install-time RPATH rewrite changes the executables' bytes - so
		# Linux crash reports never matched the uploaded debug info.
		add_link_options("-Wl,--build-id=sha1")

		# Stack canaries and checked libc string functions, which upstream
		# clang (unlike distro compilers, Apple clang and MSVC) leaves off.
		# They turn an overflow of a fixed size buffer - say, a quest string
		# longer than a log buffer - into a clean abort instead of a write
		# over the return address. _FORTIFY_SOURCE needs optimization, so it
		# is only set for optimized builds (and not Asan, which has its own
		# checked versions of these functions).
		add_compile_options("$<$<COMPILE_LANGUAGE:C,CXX>:-fstack-protector-strong>")
		add_compile_options("$<$<AND:$<CONFIG:Release,RelWithDebInfo,MinSizeRel>,$<COMPILE_LANGUAGE:C,CXX>>:-U_FORTIFY_SOURCE;-D_FORTIFY_SOURCE=2>")
	endif()
endif()

if(APPLE)
	find_program(DSYMUTIL_PROGRAM dsymutil)
	if (DSYMUTIL_PROGRAM)
		foreach(lang C CXX)
			foreach(var LINK_EXECUTABLE CREATE_SHARED_LIBRARY)
				set(CMAKE_${lang}_${var} "${CMAKE_${lang}_${var}}" "${DSYMUTIL_PROGRAM} <TARGET>")
			endforeach()
		endforeach()
	endif()

	# Using an API newer than the deployment target without an availability
	# guard would crash at runtime on the older systems the target claims to
	# support (CI builds target the oldest supported macOS - see
	# MAC_DEPLOYMENT_TARGET in .github/workflows/ci_build.py). Surface that at
	# compile time instead.
	add_compile_options(-Werror=unguarded-availability-new)
endif()

if(LINUX)
	find_program(EU_STRIP_PROGRAM eu-strip)
	if (EU_STRIP_PROGRAM)
		foreach(lang C CXX)
			foreach(var LINK_EXECUTABLE CREATE_SHARED_LIBRARY)
				set(CMAKE_${lang}_${var} "${CMAKE_${lang}_${var}}" "${EU_STRIP_PROGRAM} --strip-debug -f <TARGET>.debug <TARGET>")
			endforeach()
		endforeach()
	endif()
endif()

# Strip unreferenced code and data from optimized binaries. Every app links
# the same large static libraries, and the linker otherwise keeps whole
# object files - e.g. zlauncher carries most of the engine's GUI framework
# without ever calling it. Static initializers survive: both dead_strip and
# --gc-sections treat init_array/mod_init_func entries as roots. Scoped to
# release builds; unreachable code is still handy under a debugger.
if(NOT EMSCRIPTEN)
	set(strip_cfgs "$<CONFIG:Release,RelWithDebInfo>")
	if(MSVC)
		add_compile_options("$<$<AND:${strip_cfgs},$<COMPILE_LANGUAGE:C,CXX>>:/Gy;/Gw>")
		# RelWithDebInfo links with /DEBUG, which defaults these to off.
		add_link_options("$<${strip_cfgs}:/OPT:REF;/OPT:ICF>")
	else()
		add_compile_options("$<${strip_cfgs}:-ffunction-sections;-fdata-sections>")
		if(APPLE)
			add_link_options("$<${strip_cfgs}:-Wl,-dead_strip>")
		elseif(LINUX)
			add_link_options("$<${strip_cfgs}:-Wl,--gc-sections>")
		endif()
	endif()
endif()

# Sets <out_var> to a FetchContent PATCH_COMMAND that applies <patch> to the dependency's checkout.
# FetchContent applies it when configuring, so this also has CMake configure again when the patch
# changes; otherwise a build keeps the sources the old patch made.
function(zc_patch_command out_var patch)
	set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${patch})
	set(${out_var} git restore . && git apply ${patch} PARENT_SCOPE)
endfunction()

function(enable_unity_build UB_SUFFIX SOURCE_VARIABLE_NAME)
  set(files ${${SOURCE_VARIABLE_NAME}})
  # Generate a unique filename for the unity build translation unit
  set(unit_build_file ${CMAKE_CURRENT_BINARY_DIR}/UB_${UB_SUFFIX}.cpp)
  # Exclude all translation units from compilation
  set_source_files_properties(${files} PROPERTIES HEADER_FILE_ONLY true)
  # Open the ub file
  FILE(WRITE ${unit_build_file} "// Unity Build generated by CMake\n")
  # Add include statement for each translation unit
  foreach(source_file ${files} )
	FILE( APPEND ${unit_build_file} "#include <${CMAKE_CURRENT_SOURCE_DIR}/${source_file}>\n")
  endforeach(source_file)
  # Complement list of translation units with the name of ub
  set(${SOURCE_VARIABLE_NAME} ${${SOURCE_VARIABLE_NAME}} ${unit_build_file} PARENT_SCOPE)
endfunction(enable_unity_build)

set(ZC_INSTALL_TARGETS "")

#############################################################
# deps
#############################################################

# Emscripten >= 6.0 makes -shared produce real wasm side modules (FAKE_DYLIBS
# now defaults off), which require -fPIC objects and dynamic linking support.
# Everything is linked into a single wasm binary on web anyway, so build static.
if(EMSCRIPTEN)
	set(BUILD_SHARED_LIBS OFF)
else()
	set(BUILD_SHARED_LIBS ON)
endif()

# Don't fuse a*b+c into one fma instruction in C code. arm64 has fma and
# clang/gcc fuse by default there; x86-64 (without -mfma) never does. A fused
# op rounds once instead of twice, so results drift between architectures and
# replays desync, ex: allegro_legacy's calc_spline drew script splines a pixel
# off on arm64. Set before third_party so the vendored libraries get it too.
# C++ is left alone: -ffp-model=fast below allows fusing there, and the spots
# where it changed results are pinned by hand (see zc::math::Lerp).
if(CMAKE_C_COMPILER_ID MATCHES "Clang" OR CMAKE_C_COMPILER_ID STREQUAL "GNU")
	add_compile_options("$<$<COMPILE_LANGUAGE:C>:-ffp-contract=off>")
endif()

# The processor being targeted. CMAKE_SYSTEM_PROCESSOR reports the host when
# CMAKE_OSX_ARCHITECTURES is used to cross-compile on macs (e.g. building for
# x86_64 from an arm64 mac to run under Rosetta), so prefer that when set.
if(APPLE AND CMAKE_OSX_ARCHITECTURES)
	set(ZC_TARGET_PROCESSOR "${CMAKE_OSX_ARCHITECTURES}")
else()
	set(ZC_TARGET_PROCESSOR "${CMAKE_SYSTEM_PROCESSOR}")
endif()

add_subdirectory(third_party)

# These are primarily for allegro, to ensure it prefers vendored library headers over system headers.
if(WANT_VENDORED_ZLIB)
	include_directories(BEFORE SYSTEM "${CMAKE_CURRENT_SOURCE_DIR}/third_party/zlib/include")
endif()
if(WANT_VENDORED_LIBPNG)
	include_directories(BEFORE SYSTEM "${CMAKE_CURRENT_SOURCE_DIR}/third_party/libpng/src")
	include_directories(BEFORE SYSTEM "${CMAKE_CURRENT_BINARY_DIR}/third_party")
endif()
if(WANT_VENDORED_LIBOGG)
	include_directories(BEFORE SYSTEM "${CMAKE_CURRENT_SOURCE_DIR}/third_party/libogg/include")
endif()
if(WANT_VENDORED_LIBVORBIS)
	include_directories(BEFORE SYSTEM "${CMAKE_CURRENT_SOURCE_DIR}/third_party/libvorbis/include")
endif()
if(WANT_VENDORED_DUMB)
	include_directories(BEFORE SYSTEM "${CMAKE_CURRENT_SOURCE_DIR}/third_party/dumb/include")
endif()
if(WANT_VENDORED_LIBJPEG_TURBO)
	include_directories(BEFORE SYSTEM "${CMAKE_CURRENT_SOURCE_DIR}/third_party/libjpeg-turbo/src")
endif()

if (NOT EMSCRIPTEN)
	zc_patch_command(STDUUID_PATCH_COMMAND ${CMAKE_SOURCE_DIR}/third_party/stduuid.patch)
	FetchContent_Declare(
		stduuid
		GIT_REPOSITORY
			https://github.com/mariusbancila/stduuid
		GIT_TAG
			3afe7193facd5d674de709fccc44d5055e144d7a
		PATCH_COMMAND  ${STDUUID_PATCH_COMMAND}
		EXCLUDE_FROM_ALL
	)
	set(UUID_SYSTEM_GENERATOR ON CACHE INTERNAL "")
	FetchContent_MakeAvailable(stduuid)
endif()

set(USE_NFD OFF)
if (WANT_NFD)
	if (EMSCRIPTEN)
		message(WARNING "WANT_NFD is set, but can't support web, so ignoring")
	else()
		FetchContent_Declare(
			nativefiledialog
			GIT_REPOSITORY
				https://github.com/btzy/nativefiledialog-extended
			GIT_TAG
				660493307dd6a8d7fe5fa77cb1c23cbb18ff17c3
			EXCLUDE_FROM_ALL
		)
		set(BUILD_SHARED_LIBS_PREV ${BUILD_SHARED_LIBS})
		set(BUILD_SHARED_LIBS ON CACHE BOOL "" FORCE)
		set(NFD_INSTALL OFF CACHE BOOL "" FORCE)
		set(NFD_OVERRIDE_RECENT_WITH_DEFAULT ON CACHE BOOL "" FORCE)
		if(LINUX)
			# Use the xdg-desktop-portal backend instead of in-process GTK3.
			# The dialog is provided out-of-process by the desktop environment,
			# which works on Wayland and avoids loading GTK (and its transitive
			# libraries) into our process. Requires libdbus-1-dev to build and
			# xdg-desktop-portal at runtime (standard on modern desktops).
			set(NFD_PORTAL ON CACHE BOOL "" FORCE)
		endif()
		FetchContent_MakeAvailable(nativefiledialog) # exposed as nfd
		set(BUILD_SHARED_LIBS ${BUILD_SHARED_LIBS_PREV} CACHE BOOL "" FORCE)
		set(USE_NFD ON)
	endif()
endif()

find_package(CURL)

#############################################################
# Allegro
#############################################################

# SDL WIP:
#    cmake .. -DALLEGRO_SDL=on -DWANT_NATIVE_DIALOG=off
# https://github.com/liballeg/allegro5/issues/1335

if(APPLE)
	# OSX 12
	add_definitions(-DMAC_OS_X_VERSION_MIN_REQUIRED=120000)
else()
	add_definitions(-DALLEGRO_NO_MAGIC_MAIN)
endif()
add_definitions(-DALLEGRO_KCM_AUDIO_SRC)
# Needed to build on Mac, otherwise get this error:
#    aintern_bitmap.h:154:33: error: unknown type name 'ALLEGRO_BITMAP_WRAP'
add_definitions(-DALLEGRO_UNSTABLE)
add_compile_definitions("$<$<CONFIG:DEBUG>:DEBUGMODE>")
add_compile_definitions("$<$<CONFIG:ASAN>:DEBUGMODE>")

set(MINIMP3_INCLUDE_DIRS ${CMAKE_CURRENT_SOURCE_DIR}/include/minimp3)

if(NOT EMSCRIPTEN)
	# Vendored SDL2, used only by allegro's SDL joystick driver (see
	# WANT_SDL2_JOYSTICK below); only joystick-related subsystems are built.
	# Unlike the native evdev/HID/directinput drivers, SDL keeps working when
	# Steam Input has grabbed the controller, and it brings SDL's controller
	# database. It is the default on Windows, macOS, and Linux; setting
	# [joystick] driver = native opts back into the OS-native drivers (the
	# launcher exposes this).
	zc_patch_command(SDL2_PATCH_COMMAND ${CMAKE_SOURCE_DIR}/third_party/sdl2.patch)
	FetchContent_Declare(
	  SDL2
	  GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
	  GIT_TAG        release-2.32.10
	  GIT_SHALLOW    TRUE
	  PATCH_COMMAND  ${SDL2_PATCH_COMMAND}
	  EXCLUDE_FROM_ALL
	)
	set(SDL_SHARED OFF CACHE BOOL "" FORCE)
	set(SDL_STATIC ON CACHE BOOL "" FORCE)
	# The static lib links into the shared liballegro, so it must be PIC.
	set(SDL_STATIC_PIC ON CACHE BOOL "" FORCE)
	set(SDL_TEST OFF CACHE BOOL "" FORCE)
	set(SDL2_DISABLE_INSTALL ON CACHE BOOL "" FORCE)
	set(SDL2_DISABLE_UNINSTALL ON CACHE BOOL "" FORCE)
	set(SDL2_DISABLE_SDL2MAIN ON CACHE BOOL "" FORCE)
	set(SDL_AUDIO OFF CACHE BOOL "" FORCE)
	set(SDL_VIDEO OFF CACHE BOOL "" FORCE)
	set(SDL_RENDER OFF CACHE BOOL "" FORCE)
	set(SDL_POWER OFF CACHE BOOL "" FORCE)
	set(SDL_FILESYSTEM OFF CACHE BOOL "" FORCE)
	set(SDL_SENSOR OFF CACHE BOOL "" FORCE)
	set(SDL_LOCALE OFF CACHE BOOL "" FORCE)
	set(SDL_MISC OFF CACHE BOOL "" FORCE)
	FetchContent_MakeAvailable(SDL2)
	set(WANT_SDL2_JOYSTICK ON CACHE BOOL "" FORCE)
endif()

if(IS_BSD)
	# Allegro auto-detects Linux-only code, which then fails to compile here:
	# - linux/input.h may be installed for compatibility (evdev-proto), but it lacks the kernel
	#   types (__u16, __s32, ...) Allegro's Linux input drivers need. Joysticks come from SDL2.
	# - the ALSA driver includes <alloca.h>, which some BSDs do not have, and ALSA is a Linux API
	#   anyway. OSS and PulseAudio are used instead.
	set(ALLEGRO_HAVE_LINUX_INPUT_H FALSE CACHE INTERNAL "" FORCE)
	set(WANT_ALSA OFF CACHE BOOL "" FORCE)
endif()

FetchContent_Declare(
  allegro5
  GIT_REPOSITORY https://github.com/connorjclark/allegro5.git
  GIT_TAG        8b393afda3a04597b5f2f731752b2677654820de
  EXCLUDE_FROM_ALL
)
if(EMSCRIPTEN)
	set(SHARED OFF CACHE BOOL "" FORCE)
else()
	set(SHARED ON CACHE BOOL "" FORCE)
endif()
set(WANT_TESTS OFF CACHE BOOL "" FORCE)
set(WANT_EXAMPLES OFF CACHE BOOL "" FORCE)
set(WANT_DEMO OFF CACHE BOOL "" FORCE)
set(WANT_DOCS OFF CACHE BOOL "" FORCE)
set(WANT_IMAGE_WEBP OFF CACHE BOOL "" FORCE)
# JPEG support is always wanted: with the vendored libjpeg-turbo the find
# results are pre-seeded by third_party/CMakeLists.txt, otherwise Allegro
# finds the system libjpeg itself.
set(WANT_IMAGE_JPG ON CACHE BOOL "" FORCE)
set(WANT_OPUS OFF CACHE BOOL "" FORCE)
set(WANT_DUMB ON CACHE BOOL "" FORCE)
set(WANT_FLAC OFF CACHE BOOL "" FORCE)
set(WANT_VIDEO OFF CACHE BOOL "" FORCE)
set(WANT_MEMFILE ON CACHE BOOL "" FORCE)
# Allegro only checks the host processor before adding this flag, which is wrong
# when building for arm64 on an Intel mac.
if(ZC_TARGET_PROCESSOR MATCHES "^(arm|ARM|aarch64|AARCH64)")
	set(WANT_ALLOW_SSE "off" CACHE STRING "" FORCE)
else()
	set(WANT_ALLOW_SSE "sse3" CACHE STRING "" FORCE)
endif()
FetchContent_MakeAvailable(allegro5)
# Allegro 5 CMakeLists sets CMAKE_CONFIGURATION_TYPES in a way that doesn't work for us,
# so set it back to our value.
set(CMAKE_CONFIGURATION_TYPES Asan Debug Release RelWithDebInfo Coverage CACHE STRING INTERNAL FORCE)

# Remove stale headers that were manually copied in previous versions.
# TODO: delete this eventually.
file(REMOVE 
	"${allegro5_SOURCE_DIR}/include/allegro5/allegro_acodec.h"
	"${allegro5_SOURCE_DIR}/include/allegro5/allegro_audio.h"
	"${allegro5_SOURCE_DIR}/include/allegro5/allegro_font.h"
	"${allegro5_SOURCE_DIR}/include/allegro5/allegro_image.h"
	"${allegro5_SOURCE_DIR}/include/allegro5/allegro_native_dialog.h"
	"${allegro5_SOURCE_DIR}/include/allegro5/allegro_primitives.h"
	"${allegro5_SOURCE_DIR}/include/allegro5/internal/aintern_audio.h"
)

add_subdirectory(third_party/allegro_legacy EXCLUDE_FROM_ALL)

add_library(allegro_headers INTERFACE)
target_include_directories(allegro_headers INTERFACE
	"${allegro5_SOURCE_DIR}/addons/acodec"
	"${allegro5_SOURCE_DIR}/addons/audio"
	"${allegro5_SOURCE_DIR}/addons/font"
	"${allegro5_SOURCE_DIR}/addons/image"
	"${allegro5_SOURCE_DIR}/addons/native_dialog"
	"${allegro5_SOURCE_DIR}/addons/primitives"
	"${allegro5_BINARY_DIR}/include"
	"${allegro5_SOURCE_DIR}/include"
)

target_link_libraries(allegro-legacy PRIVATE allegro_headers)

add_library(allegro_with_legacy INTERFACE)
# allegro_main is left out: only apps that open windows link it (see "allegro_main" below).
target_link_libraries(allegro_with_legacy INTERFACE allegro_headers allegro-legacy allegro_primitives allegro_font allegro_image allegro_audio allegro_acodec allegro_memfile)
if (NOT EMSCRIPTEN)
	target_link_libraries(allegro_with_legacy INTERFACE allegro_dialog)
endif()

target_include_directories(allegro_with_legacy INTERFACE 
	"${CMAKE_CURRENT_SOURCE_DIR}/third_party/allegro_legacy/include"
	"${CMAKE_CURRENT_BINARY_DIR}/third_party/allegro_legacy/include"
)

get_target_property(ALLEGRO_LINK_LIBRARIES allegro_with_legacy INTERFACE_LINK_LIBRARIES)
list(APPEND ZC_INSTALL_TARGETS allegro allegro_main ${ALLEGRO_LINK_LIBRARIES})

if(DEFINED ENV{CI} OR ZC_OFFICIAL)
	get_target_property(ALLEGRO_CODEC_SOURCES allegro_acodec SOURCES)
	message("${ALLEGRO_CODEC_SOURCES}")
	if(NOT "ogg.c" IN_LIST ALLEGRO_CODEC_SOURCES)
		message(FATAL_ERROR "Missing support for OGG")
	endif()
	if(NOT "mp3.c" IN_LIST ALLEGRO_CODEC_SOURCES)
		message(FATAL_ERROR "Missing support for MP3")
	endif()
	if(NOT "dumb.c" IN_LIST ALLEGRO_CODEC_SOURCES)
		message(FATAL_ERROR "Missing support for DUMB")
	endif()

	get_target_property(ALLEGRO_AUDIO_SOURCES allegro_audio SOURCES)
	message("${ALLEGRO_AUDIO_SOURCES}")
	if(NOT EMSCRIPTEN AND LINUX AND NOT "pulseaudio.c" IN_LIST ALLEGRO_AUDIO_SOURCES)
		message(FATAL_ERROR "Missing support for PulseAudio")
	endif()
endif()

#############################################################
# Header and source file lists
#############################################################

set(ZELDA_MODULES
	${CMAKE_SOURCE_DIR}/modules/zelda/ZeldaCore.txt
	${CMAKE_SOURCE_DIR}/modules/zelda/ZeldaGUI.txt
	${CMAKE_SOURCE_DIR}/modules/zelda/ZeldaSprite.txt
	${CMAKE_SOURCE_DIR}/modules/zelda/ZeldaSubscreen.txt
)

set(ZQUEST_MODULES
	${CMAKE_SOURCE_DIR}/modules/zquest/ZQuestCore.txt
	${CMAKE_SOURCE_DIR}/modules/zquest/ZQuestGUI.txt
	${CMAKE_SOURCE_DIR}/modules/zquest/ZQuestMisc.txt
)

set(ZSCRIPT_MODULES
	${CMAKE_SOURCE_DIR}/modules/zscript/ParserCore.txt
	${CMAKE_SOURCE_DIR}/modules/zscript/ParserSrc.txt
)

set(LAUNCHER_MODULES
	${CMAKE_SOURCE_DIR}/modules/launcher/LauncherCore.txt
	${CMAKE_SOURCE_DIR}/modules/launcher/LauncherGUI.txt
)

foreach(module ${ZELDA_MODULES} ${ZQUEST_MODULES} ${LAUNCHER_MODULES} ${ZSCRIPT_MODULES})
	include(${module})
	set_source_files_properties(${module} PROPERTIES HEADER_FILE_ONLY true)
endforeach()

#############################################################
# Build the ZScript parser
#############################################################

find_package(BISON 3.0 QUIET)
find_package(FLEX QUIET)

if(${BISON_FOUND} AND ${FLEX_FOUND})
	if(MSVC)
		set(FLEXFLAGS "--wincompat")
	endif()
	FLEX_TARGET(ZScriptLexer ${CMAKE_SOURCE_DIR}/src/parser/ffscript.lpp ${CMAKE_SOURCE_DIR}/src/parser/lex.yy.cpp COMPILE_FLAGS ${FLEXFLAGS})
	BISON_TARGET(ZScriptParser ${CMAKE_SOURCE_DIR}/src/parser/ffscript.ypp ${CMAKE_SOURCE_DIR}/src/parser/y.tab.cpp COMPILE_FLAGS -v)
	add_flex_bison_dependency(ZScriptLexer ZScriptParser)
else()
	message(FATAL_ERROR "Flex and Bison (>= 3.0) not found. ZQuest cannot be compiled without these.")
endif()


#############################################################
# Global settings for the different platforms
#############################################################


# Windows

if(WIN32)
	# Prevents definition of min and max macros, which conflict with std::min and std::max
	add_definitions(-DNOMINMAX)

	string(REGEX MATCH "MSVC" CMAKE_COMPILER_IS_MSVC "${CMAKE_C_COMPILER_ID}")
endif()

# Turn off warnings for all targets that aren't ours (warnings for our targets are set in Misc. section)
if(NOT MSVC)
	add_compile_options(-Wno-error)
endif()

if(MSVC)
	# Build in parallel - speeds up the build on multicore machines.
	# MSVC-only options are scoped to C/C++ here and below: add_compile_options also
	# reaches assembler sources (crashpad's ASM_MARMASM files on arm64), and
	# armasm64 rejects them.
	add_compile_options("$<$<COMPILE_LANGUAGE:C,CXX>:/MP>")

	add_definitions(-D_CRT_SECURE_NO_WARNINGS)
	
	set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} /NODEFAULTLIB:LIBCD /SUBSYSTEM:WINDOWS /LARGEADDRESSAWARE /OPT:NOICF")
	set(CMAKE_EXE_LINKER_FLAGS_DEBUG "/DEBUG")

elseif(EMSCRIPTEN)
	add_definitions(-DALLEGRO_LINUX) # Mistakenly used in the source.

	add_compile_options("-m32")
	# TODO: remove?
	SET(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -m32 -static-libgcc -export-dynamic")
	SET(CMAKE_SHARED_LINKER_FLAGS "${CMAKE_SHARED_LINKER_FLAGS} -m32 -static-libgcc")

elseif(LINUX)
	add_definitions(-DALLEGRO_LINUX) # Mistakenly used in the source.
	add_definitions(-DALLEGRO_LEGACY_NO_FIX_ALIASES)

	if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
		# SET(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -static-libgcc -export-dynamic")
		SET(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -static-libgcc")
		SET(CMAKE_SHARED_LINKER_FLAGS "${CMAKE_SHARED_LINKER_FLAGS} -static-libgcc")
	endif()
endif()

if(MSVC)
	# REQUIRED or else MSVC throws internal compiler error(!)
	add_compile_options("$<$<COMPILE_LANGUAGE:C,CXX>:/fp:fast>")
elseif(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
	# Like clang's -ffp-model=fast, these let the compiler reorder float math, and gcc
	# picks different orders than clang. Replays need the same results from every
	# compiler, so where it matters the order is pinned by hand with volatile temps (ex:
	# scale_by_percent() in drawing.cpp). The gcc CI job runs every replay to catch new
	# cases.

	# https://stackoverflow.com/a/36502370/2788187
	add_compile_options(-funsafe-math-optimizations -ffinite-math-only -fno-math-errno -fno-signaling-nans -fno-rounding-math -fcx-limited-range)
elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
	add_compile_options("$<$<COMPILE_LANGUAGE:CXX>:-ffp-model=fast>")
endif()

# Optimize the math functions always, even for debug mode. This reduces many inconsistencies with replays
# in non-Release builds.
if(MSVC)
	# error D8016: '/O2' and '/RTC1' command-line options are incompatible
	# set_source_files_properties(src/base/zc_math.cpp PROPERTIES COMPILE_FLAGS /O2)
else()
	# -O3 defines __OPTIMIZE__, which clang refuses to mix with a PCH built at a
	# lower opt level (Debug/Coverage). Skip the PCH for this one file.
	set_source_files_properties(src/base/zc_math.cpp PROPERTIES COMPILE_FLAGS -O3 SKIP_PRECOMPILE_HEADERS ON)
endif()

# Make __FILE__ relative to the source directory.
if(MSVC)
	add_compile_options("$<$<COMPILE_LANGUAGE:C,CXX>:/d1trimfile:$(SolutionDir)>")
elseif(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" OR CMAKE_CXX_COMPILER_ID MATCHES "Clang")
	add_compile_options(-fmacro-prefix-map=${CMAKE_CURRENT_SOURCE_DIR}=.)
endif()

# Universal (multi-arch) mac binaries are not supported: every decision below
# that branches on ZC_TARGET_PROCESSOR can only pick one answer, which would
# misconfigure at least one slice of a fat build. To support them:
#   1. Apply x86-only flags per-slice with -Xarch, e.g.
#      add_compile_options(-Xarch_x86_64 -mssse3). The SIMD dispatch in
#      tiles.cpp is preprocessor-based (__SSSE3__ / __ARM_NEON), so it is
#      already per-slice correct.
#   2. Move the JIT backend selection out of CMake and into the preprocessor:
#      always compile every native backend file, guard each with its arch
#      macro (__x86_64__ / __aarch64__), and define ZC_JIT_BACKEND in a header
#      from those same macros so each slice self-selects its backend.
#   3. Build the third-party dependencies as universal too.
# Instead, the release CI builds each arch separately and merges the results
# with lipo - see the `build` command in .github/workflows/ci_build.py.
list(LENGTH ZC_TARGET_PROCESSOR zc_num_target_processors)
if(zc_num_target_processors GREATER 1)
	message(FATAL_ERROR "Universal binaries (multiple archs in CMAKE_OSX_ARCHITECTURES) are not supported yet - build each arch separately.")
endif()

if((CMAKE_CXX_COMPILER_ID STREQUAL "GNU" OR CMAKE_CXX_COMPILER_ID MATCHES "Clang")
		AND ZC_TARGET_PROCESSOR MATCHES "x86_64|AMD64|amd64|i.86")
	add_compile_options(-mssse3)
endif()

get_property(is_multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
if(is_multi_config)
	set(BUILD_FOLDER "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>")
else()
	set(BUILD_FOLDER "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}")
endif()

#############################################################
# Allegro Graphics Addons
#############################################################

add_library(alpng STATIC
	third_party/al_loadpng/loadpng.c
	third_party/al_loadpng/regpng.c
	third_party/al_loadpng/savepng.c
)
target_link_libraries(alpng PUBLIC
	allegro_with_legacy
	PNG::PNG
)
target_include_directories(alpng PUBLIC
	third_party/al_loadpng
)
list(APPEND IMAGELIBS alpng)

add_library(algif STATIC
	third_party/al_gif/src/save_gif.cpp
	third_party/al_gif/src/load_gif.cpp
)
target_include_directories(algif PUBLIC
	third_party/al_gif/include
)
target_link_libraries(algif PUBLIC allegro_with_legacy)
list(APPEND IMAGELIBS algif)

add_library(al5img STATIC
	src/al5_img/src/al5_img.c
)
target_include_directories(al5img PUBLIC
	src/al5_img/include
)
target_link_libraries(al5img PUBLIC allegro_with_legacy algif)
list(APPEND IMAGELIBS al5img)

#############################################################
# Common libraries
#############################################################

set(base_sources
	src/base/about.cpp
	src/base/check.cpp
	src/base/containers.cpp
	src/base/crash_backtrace.cpp
	src/base/general.cpp
	src/base/md5.cpp
	src/base/process_management.cpp
	src/base/random.cpp
	src/base/sin1.cpp
	src/base/utf8.cpp
	src/base/util.cpp
	src/base/version.cpp
	src/base/win_encoding.cpp
	src/base/zapp.cpp
	src/base/zc_math.cpp
	src/base/zfix.cpp
)
if (EMSCRIPTEN)
	list(APPEND base_sources src/base/emscripten_utils.cpp)
endif()
add_library(base STATIC ${base_sources})
target_link_libraries(base PUBLIC fmt nlohmann_json::nlohmann_json)
target_include_directories(base PUBLIC src)
if(CURL_FOUND)
	target_sources(base PRIVATE src/base/http.cpp)
	target_link_libraries(base PUBLIC CURL::libcurl ZLIB::ZLIB)
	target_compile_definitions(base PUBLIC HAS_CURL)
else()
	message(WARNING "libcurl not found - disabling base/http.cpp")
endif()
if(NOT WIN32)
	target_include_directories(base PUBLIC include/pstream)
endif()

add_library(zalleg STATIC
	src/zalleg/colors.cpp
	src/zalleg/files.cpp
	src/zalleg/gui.cpp
	src/zalleg/new_menu.cpp
	src/zalleg/packfile.cpp
	src/zalleg/pal_tables.cpp
	src/zalleg/render.cpp
	src/zalleg/render_tree.cpp
	src/zalleg/zalleg.cpp
	src/zalleg/zqdialog.cpp
	src/zalleg/zsys.cpp
)
if(APPLE)
	target_sources(zalleg PRIVATE src/zalleg/zalleg_osx.mm)
	set_source_files_properties(src/zalleg/zalleg_osx.mm
		PROPERTIES COMPILE_OPTIONS "-x;objective-c++")
endif()
target_link_libraries(zalleg PUBLIC base allegro_with_legacy zconsolelogger ${IMAGELIBS})
if (USE_NFD)
	target_link_libraries(zalleg PUBLIC nfd)
	target_compile_definitions(zalleg PUBLIC HAS_NFD)
	list(APPEND ZC_INSTALL_TARGETS nfd)
endif()

add_subdirectory(src/components)

if(WANT_ZC_TESTS)
	add_executable(base_test_runner
		src/test_runner/base_test_runner.cpp
		src/test_runner/test_runner.cpp
		src/components/scc/scc_test.cpp
		src/base/zc_math_test.cpp
		src/base/zfix_test.cpp
		src/base/containers_test.cpp
		src/base/utf8_test.cpp
		src/base/util_test.cpp
		src/base/process_management_test.cpp
		src/base/win_encoding_test.cpp
		src/zalleg/lzss_test.cpp
		src/zalleg/unicode_test.cpp
		src/core/msgstr_test.cpp
		src/core/msgstr.cpp
		src/zc/wasm_structurer_test.cpp
		src/zc/wasm_structurer.cpp
	)
	target_link_libraries(base_test_runner PRIVATE base scc allegro_with_legacy)

	if(DEFINED ENV{CI})
		list(APPEND ZC_INSTALL_TARGETS base_test_runner)
	endif()
endif()

set(core_sources
	src/core/autocombo.cpp
	src/core/combo.cpp
	src/core/cpool.cpp
	src/core/cpos_info.cpp
	src/core/dmap.cpp
	src/core/fonts.cpp
	src/core/handles.cpp
	src/core/hotkey.cpp
	src/core/initdata.cpp
	src/core/jwinfsel.cpp
	src/core/mapscr.cpp
	src/core/misctypes.cpp
	src/core/msg_scroll.cpp
	src/core/msgstr.cpp
	src/core/qrs.cpp
	src/core/qst_advmusic.cpp
	src/core/qst_cheats.cpp
	src/core/qst_colors.cpp
	src/core/qst_comboaliases.cpp
	src/core/qst_combos.cpp
	src/core/qst_csets.cpp
	src/core/qst_dmaps.cpp
	src/core/qst_doors.cpp
	src/core/qst_favorites.cpp
	src/core/qst_ffscript.cpp
	src/core/qst_guys.cpp
	src/core/qst_header.cpp
	src/core/qst_herosprites.cpp
	src/core/qst_icons.cpp
	src/core/qst_initdata.cpp
	src/core/qst_itemdropsets.cpp
	src/core/qst_items.cpp
	src/core/qst_maps.cpp
	src/core/qst_midis.cpp
	src/core/qst_misc.cpp
	src/core/qst_rules.cpp
	src/core/qst_sfx.cpp
	src/core/qst_strings.cpp
	src/core/qst_subscreen.cpp
	src/core/qst_tiles.cpp
	src/core/qst_weapons.cpp
	src/core/qst.cpp
	src/core/trigger_graph.cpp
	src/core/weapon_data.cpp
	src/core/zdefs.cpp
)
# The qr_* value -> name table is generated from the enum in qrs.h so the two cannot
# drift. Regenerates whenever qrs.h or the generator changes.
set(qr_names_cpp ${CMAKE_CURRENT_BINARY_DIR}/generated/qr_names.cpp)
add_custom_command(
	OUTPUT ${qr_names_cpp}
	COMMAND ${PYTHON} ${CMAKE_CURRENT_SOURCE_DIR}/scripts/gen_qr_names.py
		${CMAKE_CURRENT_SOURCE_DIR}/src/core/qrs.h ${qr_names_cpp}
	DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/scripts/gen_qr_names.py
		${CMAKE_CURRENT_SOURCE_DIR}/src/core/qrs.h
	COMMENT "Generating quest rule name table"
	VERBATIM
)

add_library(core STATIC ${core_sources} ${qr_names_cpp})
target_link_libraries(core PUBLIC zalleg scc zasm)

# std::execution supplementation.
# For std::execution::par, seq, and par_unseq.
# On compilers with support poolSTL does nothing, else poolSTL aliases poolstl::par to the std::execution policies.
# This way users may write code using standard std::execution and still support platforms lacking support.
# Source: https://github.com/alugowski/poolSTL/blob/main/tests/CMakeLists.txt
FetchContent_Declare(
	poolSTL
	GIT_REPOSITORY https://github.com/alugowski/poolSTL
	GIT_TAG 26d95b90aea7c36732a2df50df1c6fa26c96f93e
	GIT_SHALLOW TRUE
	EXCLUDE_FROM_ALL
)
FetchContent_MakeAvailable(poolSTL)
add_library(poolSTL_tbb INTERFACE)
target_link_libraries(poolSTL_tbb INTERFACE poolSTL)
if ("${CMAKE_CXX_COMPILER_ID}" MATCHES "Clang" OR "${CMAKE_CXX_COMPILER_ID}" STREQUAL "GNU")
    # GCC and Clang require TBB for std::execution::par.
    # MinGW will compile std::execution::par without TBB, but performance is sequential. (Verified as of MinGW 13).
    find_package(TBB)
    if (TBB_FOUND)
		message("Linking TBB")
        target_link_libraries(poolSTL_tbb INTERFACE TBB::tbb)
    else()
        message("No TBB - using poolSTL fallback")
        # Prevent including <execution>, as doing that requires linking against TBB on newer GCC/Clang.
        # User code must not #include <execution> either.
        target_compile_definitions(poolSTL_tbb INTERFACE POOLSTL_STD_SUPPLEMENT_NO_INCLUDE)
		target_compile_definitions(poolSTL_tbb INTERFACE POOLSTL_STD_SUPPLEMENT_FORCE)
    endif()
endif()

if(CMAKE_CXX_COMPILER_ID MATCHES "MSVC")
	target_link_options(base PRIVATE "/WHOLEARCHIVE")
elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
	target_link_options(base PRIVATE "-force_load")
endif()

add_library(zcgui STATIC
	src/gui/buildutil.cpp
	src/gui/button.cpp
	src/gui/checkbox_qr.cpp
	src/gui/checkbox.cpp
	src/gui/colorsel.cpp
	src/gui/common.cpp
	src/gui/ddpanel.cpp
	src/gui/dialog_ref.cpp
	src/gui/dialog_runner.cpp
	src/gui/drop_down_list.cpp
	src/gui/editbox.cpp
	src/gui/EditboxModel.cpp
	src/gui/EditboxView.cpp
	src/gui/frame.cpp
	src/gui/grid.cpp
	src/gui/jwin_a5.cpp
	src/gui/jwin.cpp
	src/gui/label.cpp
	src/gui/list_data.cpp
	src/gui/list.cpp
	src/gui/menu.cpp
	src/gui/radio.cpp
	src/gui/radioset.cpp
	src/gui/scrolling_pane.cpp
	src/gui/size.cpp
	src/gui/switcher.cpp
	src/gui/tab_ctl.cpp
	src/gui/tabpanel.cpp
	src/gui/tabref.cpp
	src/gui/text_field.cpp
	src/gui/top_level.cpp
	src/gui/widget.cpp
	src/gui/window.cpp
	src/gui/slider.cpp
	src/gui/ditherprev.cpp
	src/gui/separator.cpp
)
target_link_libraries(zcgui PUBLIC core)
target_include_directories(zcgui PRIVATE src)

#############################################################
# ZConsole
#############################################################

if(WIN32)
	add_executable(zconsole src/zconsole/ConsoleLoggerHelper.cpp)
	target_link_options(zconsole PRIVATE "/SUBSYSTEM:CONSOLE")
	list(APPEND ZC_INSTALL_TARGETS zconsole)
endif()

add_library(zconsolelogger STATIC src/zconsole/ConsoleLogger.cpp)
target_link_libraries(zconsolelogger PUBLIC allegro_with_legacy base)
target_include_directories(zconsolelogger PUBLIC src)

#############################################################
# Networking
#############################################################

if(NOT WANT_WEBSOCKETS)
	add_library(websocket INTERFACE)
	target_sources(websocket INTERFACE src/zc/websocket_pool_unsupported.cpp)
elseif(EMSCRIPTEN)
	add_library(websocket INTERFACE)
	target_sources(websocket INTERFACE src/zc/websocket_pool_web.cpp)
else()
	find_package(OpenSSL)

	FetchContent_Declare(
		asio
		GIT_REPOSITORY
			https://github.com/chriskohlhoff/asio.git
		GIT_TAG
			ed5db1b50136bace796062c1a6eab0df9a74f8fa
		CONFIGURE_COMMAND ""
		BUILD_COMMAND ""
		EXCLUDE_FROM_ALL
	)
	FetchContent_MakeAvailable(asio)
	add_library(asio INTERFACE)
	target_include_directories(asio INTERFACE ${asio_SOURCE_DIR}/asio/include)

	FetchContent_Declare(
		websocketpp
		GIT_REPOSITORY
			https://github.com/zaphoyd/websocketpp.git
		GIT_TAG
			b9aeec6eaf3d5610503439b4fae3581d9aff08e8
		EXCLUDE_FROM_ALL
	)
	FetchContent_MakeAvailable(websocketpp)

	add_library(websocket INTERFACE)
	# SYSTEM: websocketpp uses parts of the standard library that C++23 deprecates.
	target_include_directories(websocket SYSTEM INTERFACE ${websocketpp_SOURCE_DIR})
	target_compile_definitions(websocket INTERFACE _WEBSOCKETPP_CPP11_STL_ ASIO_STANDALONE)
	target_link_libraries(websocket INTERFACE asio)
	if (OpenSSL_FOUND)
		target_link_libraries(websocket INTERFACE OpenSSL::SSL)
		target_compile_definitions(websocket INTERFACE HAS_SSL)
	endif()

	target_sources(websocket INTERFACE src/zc/websocket_pool_native.cpp)
	# websocketpp cmake stomps on ours ...
	set(CMAKE_CONFIGURATION_TYPES Asan Debug Release RelWithDebInfo Coverage CACHE STRING INTERNAL FORCE)
endif()

#############################################################
# Zelda
#############################################################

if(MSVC)
	list(APPEND ZELDAEXTRASOURCES icons/zc_icon.rc)

elseif(LINUX)
	list(APPEND ZELDAEXTRASOURCES icons/zc_icon.c)
endif()

if(UNITY_BUILD)
	enable_unity_build(ZeldaCore ZELDA_CORE_SOURCES)
	enable_unity_build(ZeldaGUI ZELDA_GUI_SOURCES)
	enable_unity_build(ZeldaSprite ZELDA_SPRITE_SOURCES)
	enable_unity_build(ZeldaSubscreen ZELDA_SUBSCREEN_SOURCES)
endif()

add_executable(zplayer ${ZELDA_CORE_SOURCES} ${ZELDA_GUI_SOURCES} ${ZELDA_SPRITE_SOURCES} ${ZELDA_SUBSCREEN_SOURCES} ${ZELDA_SCRIPTING_SOURCES} ${ZELDAEXTRASOURCES} ${ZELDA_MODULES})
target_compile_definitions(zplayer PRIVATE IS_PLAYER)
set_property(TARGET zplayer PROPERTY VS_DPI_AWARE "PerMonitor")
target_include_directories(zplayer PRIVATE include/xxhash)
target_link_libraries(zplayer PRIVATE core zcsound zconsolelogger zcgui worker_pool websocket poolSTL_tbb imgui_color_text_edit)
if (NOT EMSCRIPTEN)
	target_link_libraries(zplayer PRIVATE stduuid)
	target_compile_definitions(zplayer PRIVATE HAS_UUID)
endif()
if(CURL_FOUND)
	target_sources(zplayer PRIVATE src/zc/replay_upload.cpp)
else()
	message(WARNING "libcurl not found - disabling zc/replay_upload.cpp")
endif()

if(WIN32)
	target_link_libraries(zplayer PRIVATE winmm)
endif()

target_link_libraries(zplayer PRIVATE imgui)

if(JIT_BACKEND STREQUAL "default")
	if(EMSCRIPTEN)
		set(JIT_BACKEND "wasm")
	elseif(CMAKE_SIZEOF_VOID_P EQUAL 8 AND ZC_TARGET_PROCESSOR MATCHES "x86_64|AMD64|amd64")
		set(JIT_BACKEND "x64")
	elseif(CMAKE_SIZEOF_VOID_P EQUAL 8 AND ZC_TARGET_PROCESSOR MATCHES "arm64|aarch64|ARM64")
		set(JIT_BACKEND "a64")
	else()
		set(JIT_BACKEND "none")
	endif()
endif()

if(JIT_BACKEND STREQUAL "none")
	target_sources(zplayer PUBLIC src/zc/scripting/jit/jit_none.cpp)
	# This is defined on base b/c currently qst.cpp relies on ffscript.h
	# TODO: refactor qst.cpp / FFCore.
	target_compile_definitions(base PUBLIC ZC_JIT_BACKEND=0)
elseif(JIT_BACKEND STREQUAL "x64" OR JIT_BACKEND STREQUAL "a64")
	# The native backends share an architecture-neutral driver (jit_shared.cpp)
	# and provide only code generation (jit_x64.cpp / jit_a64.cpp).
	target_sources(zplayer PUBLIC src/zc/scripting/jit/jit_shared.cpp)
	if(JIT_BACKEND STREQUAL "x64")
		target_sources(zplayer PUBLIC src/zc/scripting/jit/jit_x64.cpp)
		target_compile_definitions(base PUBLIC ZC_JIT_BACKEND=1)
	else()
		target_sources(zplayer PUBLIC src/zc/scripting/jit/jit_a64.cpp)
		target_compile_definitions(base PUBLIC ZC_JIT_BACKEND=3)
	endif()

	FetchContent_Declare(
		asmjit
		GIT_REPOSITORY
			https://github.com/connorjclark/asmjit.git
		GIT_TAG
			a69299674c04236ccadd01c46f8463190a0b8ee2
		EXCLUDE_FROM_ALL
	)
	FetchContent_MakeAvailable(asmjit)
	target_link_libraries(zplayer PRIVATE asmjit)
	list(APPEND ZC_INSTALL_TARGETS asmjit)

	get_target_property(asm_compile_options asmjit COMPILE_OPTIONS)
	string(REPLACE "$<NOT:$<CONFIG:Debug>>" "$<NOT:$<CONFIG:Debug,Asan>>" asm_compile_options "${asm_compile_options}")
	set_target_properties(asmjit PROPERTIES COMPILE_OPTIONS "${asm_compile_options}")
elseif(JIT_BACKEND STREQUAL "wasm")
	target_sources(zplayer PUBLIC src/zc/scripting/jit/jit_wasm.cpp src/zc/wasm_structurer.cpp)
	target_compile_definitions(base PUBLIC ZC_JIT_BACKEND=2)
else()
	message(FATAL_ERROR "Invalid value for JIT_BACKEND")
endif()

if(CMAKE_SIZEOF_VOID_P EQUAL 4 AND WIN32)
	target_compile_definitions(zplayer PRIVATE ZC_WIN_32)
endif()

# For some reason compilation fails in CI, but only for ubuntu clang job...
#   Linking CXX executable RelWithDebInfo/zscript
#   /usr/bin/ld: /usr/bin/ld: DWARF error: invalid or unhandled FORM value: 0x23
#   RelWithDebInfo/libzcbase.a(zsys.cpp.o): in function `temp_name(char*)':
# NOTE: no longer really needed, given we now have stack traces for new quests. so let's remove from build process.
# if(NOT EMSCRIPTEN AND NOT (DEFINED ENV{CI} AND CMAKE_CXX_COMPILER_ID MATCHES "Clang"))
# 	file(GLOB_RECURSE zscript_binding_files "resources/include/bindings/*.zh")
# 	list(REMOVE_ITEM zscript_binding_files "${CMAKE_CURRENT_SOURCE_DIR}/resources/include/bindings/qrs.zh")
# 	add_custom_command(
# 		COMMAND ${PYTHON} ${CMAKE_CURRENT_SOURCE_DIR}/scripts/generate_zasm_context_strings.py --build_folder "${BUILD_FOLDER}"
# 		OUTPUT ${CMAKE_CURRENT_SOURCE_DIR}/src/zc/scripting/context_strings.cpp
# 		DEPENDS scripts/generate_zasm_context_strings.py ${zscript_binding_files}
# 	)
# 	add_custom_target(gen_zscript_context_strings DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/zc/scripting/context_strings.cpp zscript)
# 	add_dependencies(zplayer gen_zscript_context_strings)
# endif()

# qr generation
set(gen_zscript_qr_enum scripts/generate_qr_constants.py)
add_custom_command(
	COMMAND ${PYTHON} ${CMAKE_CURRENT_SOURCE_DIR}/scripts/generate_qr_constants.py --build_folder "${BUILD_FOLDER}"
	OUTPUT ${CMAKE_CURRENT_SOURCE_DIR}/resources/include/bindings/qrs.zh
	DEPENDS ${gen_zscript_qr_enum}
)
add_custom_target(gen_zscript_qr_enum DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/resources/include/bindings/qrs.zh zeditor)


#############################################################
# ZQuest
#############################################################

if(MSVC)
	list(APPEND ZQUESTEXTRASOURCES icons/zq_icon.rc)
elseif(LINUX)
	list(APPEND ZQUESTEXTRASOURCES icons/zq_icon.c)
endif()

if(UNITY_BUILD)
	enable_unity_build(ZQuestCore ZQUEST_CORE_SOURCES)
	enable_unity_build(ZQuestGUI ZQUEST_GUI_SOURCES)
	enable_unity_build(ZQuestMisc ZQUEST_MISC_SOURCES)
	enable_unity_build(ZQuestZScript PARSER_SOURCES)
endif()

add_executable(zeditor ${ZQUEST_CORE_SOURCES} ${ZQUEST_GUI_SOURCES} ${ZQUEST_MISC_SOURCES} ${ZQUESTEXTRASOURCES} ${ZQUEST_MODULES})
set_property(TARGET zeditor PROPERTY VS_DPI_AWARE "PerMonitor")

target_link_libraries(zeditor PUBLIC core zconsolelogger zcgui zcsound zasm)
target_include_directories(zeditor PRIVATE src)

if(MSVC)
	target_compile_definitions(zcsound PRIVATE ZCM_DLL)
	target_compile_definitions(zplayer PRIVATE ZCM_DLL_IMPORT)
	target_compile_definitions(zeditor PRIVATE ZCM_DLL_IMPORT)
endif()
target_compile_definitions(zeditor PRIVATE IS_EDITOR)

if(WIN32)
	set_source_files_properties(
		src/zq/dialog/itemeditor.cpp
		src/dialog/init_data.cpp
		src/zq/dialog/comboeditor.cpp
		src/zq/dialog/combowizard.cpp
		src/zq/dialog/subscr_props.cpp
		PROPERTIES COMPILE_FLAGS "/bigobj"
	)
endif()

# Dialog code is UI glue with no perf-sensitive code, but the templated GUI
# builder DSL makes these by far the slowest files in the project to compile
# at high optimization levels (-O3 spends most of its time inlining the widget
# trees). Dialing back the inlining cuts their compile time by ~25% with no
# observable difference. /Ob1 for MSVC, which keeps /O2's speed optimizations
# but only inlines functions marked inline. -Oz for Clang, which also compiles
# faster than -O1 and makes the dialog code much smaller: each widget otherwise
# inlines its shared_ptr and callback cleanup paths (zeditor is ~20% smaller).
# GCC only has -Oz since 12, so it gets -Os.
if(MSVC)
	set(zc_dialog_opt_flag /Ob1)
elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
	set(zc_dialog_opt_flag -Oz)
else()
	set(zc_dialog_opt_flag -Os)
endif()
file(GLOB zc_dialog_sources CONFIGURE_DEPENDS src/dialog/*.cpp src/zc/dialog/*.cpp src/zq/dialog/*.cpp)
# The Xcode generator rejects per-config per-source COMPILE_OPTIONS; that
# build is only used for profiling, so just let it compile dialog/ slower.
if(NOT CMAKE_GENERATOR STREQUAL "Xcode")
	set_source_files_properties(${zc_dialog_sources} PROPERTIES
		COMPILE_OPTIONS "$<$<CONFIG:Release,RelWithDebInfo>:${zc_dialog_opt_flag}>")
endif()

#############################################################
# ZScript parser
#############################################################

if(${BISON_FOUND} AND ${FLEX_FOUND})
	add_executable(zscript ${ZSCRIPT_CORE_SOURCES} ${PARSER_SOURCES} ${BISON_ZScriptParser_OUTPUTS} ${FLEX_ZScriptLexer_OUTPUTS} ${ZSCRIPT_MODULES})
	target_include_directories(zscript PRIVATE src)
	# The compiler is a plain command line tool: it must not depend on Allegro.
	target_link_libraries(zscript PRIVATE base zasm ${ZSCRIPTLIBSEXTRA})
	target_compile_definitions(zscript PRIVATE IS_PARSER)
	if(MSVC)
		# Every executable gets /SUBSYSTEM:WINDOWS (no console window when the editor runs the
		# compiler), which expects WinMain. Keep the plain main() entry point.
		target_link_options(zscript PRIVATE "/ENTRY:mainCRTStartup")
	endif()
endif()

#############################################################
# Launcher
#############################################################

if(MSVC)
	list(APPEND LAUNCHEREXTRASOURCES icons/zl_icon.rc)
elseif(LINUX)
	list(APPEND LAUNCHEREXTRASOURCES icons/zl_icon.c)
endif()

add_executable(zlauncher ${LAUNCHER_SOURCES} ${LAUNCHER_GUI_SOURCES} ${LAUNCHEREXTRASOURCES})
target_compile_definitions(zlauncher PRIVATE IS_LAUNCHER)
set_property(TARGET zlauncher PROPERTY VS_DPI_AWARE "PerMonitor")
target_link_libraries(zlauncher PRIVATE core zcgui zconsolelogger)

#############################################################
# Standalone
#############################################################

if(WIN32)
	add_executable(zstandalone src/standalone/standalone.cpp)
	target_link_options(zstandalone PRIVATE "/SUBSYSTEM:WINDOWS")
	add_dependencies(zeditor zstandalone)
	list(APPEND ZC_INSTALL_TARGETS zstandalone)
endif()

#############################################################
# ZUpdater
#############################################################

if(WANT_ZUPDATER AND WIN32)
	if(NOT CURL_FOUND)
		message(WARNING "WANT_ZUPDATER is set, but could not find curl, so ignoring")
	else()
		set(BUILD_ZUPDATER TRUE)
	endif()
endif()

if(BUILD_ZUPDATER)
	# TODO give zupdater its own icon.
	if(MSVC)
		list(APPEND UPDATEREXTRASOURCES icons/zl_icon.rc)
	elseif(LINUX)
		list(APPEND UPDATEREXTRASOURCES icons/zl_icon.c)
	endif()

	add_executable(zupdater src/zupdater/zupdater.cpp ${UPDATEREXTRASOURCES})
	target_compile_definitions(zupdater PRIVATE ZUPDATER)
	target_link_libraries(zupdater PRIVATE base CURL::libcurl)
	target_include_directories(zupdater PRIVATE src)
	if(WIN32)
		# No console window, but keep the plain main() entry point.
		target_link_options(zupdater PRIVATE "/SUBSYSTEM:WINDOWS" "/ENTRY:mainCRTStartup")
	endif()

	FetchContent_Declare(
		miniz
		GIT_REPOSITORY
			https://github.com/richgel999/miniz.git
		GIT_TAG
			9ae305f6e109f8f1fbd2130458f1ee6197269b3b
		EXCLUDE_FROM_ALL
	)
	set(BUILD_SHARED_LIBS_PREV ${BUILD_SHARED_LIBS})
	set(BUILD_SHARED_LIBS OFF)
	FetchContent_MakeAvailable(miniz)
	set(BUILD_SHARED_LIBS ${BUILD_SHARED_LIBS_PREV} CACHE BOOL "" FORCE)
	target_link_libraries(zupdater PRIVATE miniz)
endif()

#############################################################
# allegro_main
#############################################################

# On macOS, Allegro's "magic main" renames each app's main() and runs it on a thread
# under an NSApplication, which apps that open windows need. allegro_main supplies the
# real main(). (Elsewhere ALLEGRO_NO_MAGIC_MAIN is set and this does nothing.)
foreach(target zplayer zeditor zlauncher base_test_runner)
	if(TARGET ${target})
		target_link_libraries(${target} PRIVATE allegro_main)
	endif()
endforeach()

#############################################################
# Windows manifest
#############################################################

# Run with UTF-8 as the process code page, so the narrow-char APIs (argv, fopen,
# std::ifstream, ...) take the UTF-8 strings Allegro and the file dialogs use. Otherwise a
# path with a non-ASCII character (like "Créateur") is read in the ANSI code page and the
# file can't be found. Needs Windows 10 1903+; older versions ignore it.
if(MSVC)
	foreach(target zplayer zeditor zscript zlauncher zstandalone zupdater zconsole base_test_runner)
		if(TARGET ${target})
			target_sources(${target} PRIVATE src/windows.manifest)
		endif()
	endforeach()
endif()

#############################################################
# Emscripten
#############################################################

if (EMSCRIPTEN)
	target_link_options(zplayer PRIVATE "SHELL:-s EXPORTED_FUNCTIONS=_main,_get_shareable_url,_zc_web_display_size_changed,_em_do_commands,_em_get_register,_em_set_register,_em_set_guarded_register,_em_runtime_script_debug,_em_log_error,_em_pod_read,_em_pod_write,_em_allocatemem,_em_writepodarr,_em_class_read,_em_class_write,_em_string_compare,_em_ref_change,_em_mark_type_stack,_em_arraysize -s EXPORTED_RUNTIME_METHODS=cwrap,wasmMemory")
	target_link_options(zeditor PRIVATE "SHELL:-s EXPORTED_FUNCTIONS=_main,_get_shareable_url,_open_test_mode")
	# zscript never suspends (the playground calls compile_script synchronously), so it skips
	# ASYNCIFY, which would otherwise instrument every function for nothing.
	target_link_options(zscript PRIVATE "SHELL:-no-pthread -s ASYNCIFY=0 -s EXPORTED_FUNCTIONS=_main,_compile_script -s EXPORTED_RUNTIME_METHODS=cwrap,FS,PROXYFS")
	set_target_properties(zscript PROPERTIES SUFFIX ".mjs")
endif()

#############################################################
# Misc.
#############################################################

set(zc_targets base zalleg core zeditor zplayer zlauncher zcgui zcsound zscript zconsolelogger)
set(zc_apps zeditor zplayer zlauncher zscript zconsolelogger)

if(BUILD_ZUPDATER)
	list(APPEND zc_targets zupdater)
	list(APPEND zc_apps zupdater)
endif()

check_cxx_compiler_flag(-Wno-nan-infinity-disabled COMPILER_SUPPORTS_WNO_NAN_INFINITY_DISABLED)

set(zc_clang_errors
	-Werror=array-bounds
	-Werror=dangling-else
	-Werror=delete-non-abstract-non-virtual-dtor
	-Werror=deprecated-declarations
	-Werror=deprecated-this-capture
	-Werror=deprecated-volatile
	-Werror=dynamic-class-memaccess
	-Werror=empty-body
	-Werror=format
	-Werror=ignored-attributes
	-Werror=inconsistent-missing-override
	-Werror=missing-braces
	-Werror=overloaded-virtual
	-Werror=pessimizing-move
	-Werror=return-type
	-Werror=sometimes-uninitialized
	-Werror=string-plus-int
	-Werror=tautological-constant-compare
	-Werror=tautological-constant-out-of-range-compare
	-Werror=tautological-overlap-compare
	-Werror=type-limits
	-Werror=uninitialized
	-Werror=unknown-pragmas
	-Werror=unqualified-std-cast-call
	-Werror=unreachable-code
	-Werror=unsequenced
	-Werror=unused-but-set-variable
	-Werror=unused-const-variable
	-Werror=unused-parameter
	-Werror=unused-private-field
	-Werror=vexing-parse

	# TODO: these are pretty annoying to fix and are low-value
	-Wno-self-assign
	-Wno-switch
	-Wno-unused-lambda-capture
	-Wno-write-strings
)
if(COMPILER_SUPPORTS_WNO_NAN_INFINITY_DISABLED)
	list(APPEND zc_clang_errors -Wno-nan-infinity-disabled)
endif()
# libstdc++ before 12.4 (Ubuntu 22.04 has 12.3) uses the deprecated
# std::get_temporary_buffer in std::stable_sort, and clang reports that in our
# code. Don't make deprecations an error there.
if(CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
	include(CheckCXXSourceCompiles)
	include(CMakePushCheckState)
	cmake_push_check_state()
	set(CMAKE_REQUIRED_FLAGS "${CMAKE_REQUIRED_FLAGS} -Werror=deprecated-declarations")
	check_cxx_source_compiles("
		#include <algorithm>
		int main() { int v[2] = {1, 0}; std::stable_sort(v, v + 2); }
	" ZC_STABLE_SORT_HAS_NO_DEPRECATION)
	cmake_pop_check_state()
	if(NOT ZC_STABLE_SORT_HAS_NO_DEPRECATION)
		list(APPEND zc_clang_errors -Wno-error=deprecated-declarations)
	endif()
endif()
set(zc_gcc_errors
	-Werror=array-bounds
	-Werror=dangling-else
	-Werror=deprecated-declarations
	-Werror=format
	
	# TODO: gcc catches more than clang, still need to fix these
	# -Werror=empty-body
	# -Werror=ignored-attributes
	# -Werror=missing-braces
	# -Werror=return-type
	# -Werror=type-limits
	# -Werror=uninitialized
	# -Werror=unknown-pragmas
	# -Werror=unreachable-code
	# -Werror=unused-but-set-variable
	# -Werror=unused-const-variable
	# -Werror=unused-parameter

	# C++ only flags.
	$<$<COMPILE_LANGUAGE:CXX>:-Werror=class-memaccess>
	$<$<COMPILE_LANGUAGE:CXX>:-Werror=delete-non-virtual-dtor>
	# $<$<COMPILE_LANGUAGE:CXX>:-Werror=overloaded-virtual>
	$<$<COMPILE_LANGUAGE:CXX>:-Werror=pessimizing-move>

	# GCC currently gives some false positives for format-overflow.
	# https://gcc.gnu.org/bugzilla/show_bug.cgi?id=108091
	-Wno-error=format-overflow

	# TODO: these are pretty annoying to fix and are low-value
	-Wno-switch
	-Wno-write-strings
)
set(zc_msvc_errors
	/we4068 # unknown pragma
	/we4100 # unreferenced formal parameter
	/we4390 # empty controlled statement
	/we4700 # uninitialized local variable used
	/we4715 # not all control paths return a value
	# /we4702 # unreachable code
	# /we4996 # deprecated declaration
	# /we5038
	# /we4265
)

foreach(target IN LISTS zc_targets)
	target_compile_definitions(${target} PRIVATE ZC_APP_NAME="${target}")
	target_compile_definitions(${target} PRIVATE "$<$<CONFIG:DEBUG>:DCHECK_IS_ON>")
	target_compile_definitions(${target} PRIVATE "$<$<CONFIG:ASAN>:DCHECK_IS_ON>")
endforeach()

if(WANT_SENTRY)
	set(SENTRY_VERSION 0.17.4)
	FetchContent_Declare(sentry
		URL https://github.com/getsentry/sentry-native/releases/download/${SENTRY_VERSION}/sentry-native.zip
		EXCLUDE_FROM_ALL
	)
	set(SENTRY_BACKEND crashpad CACHE INTERNAL "")
	set(SENTRY_BUILD_SHARED_LIBS OFF CACHE INTERNAL "")
	FetchContent_MakeAvailable(sentry)

	if(WIN32)
		# sentry-native targets the Windows version CMake runs on, so it imports WaitOnAddress
		# (Windows 8+), and no exe linking it starts on Windows 7. Target Windows 7 instead; sentry
		# falls back to polling there. See docs/windows_support.md.
		get_target_property(sentry_defs sentry COMPILE_DEFINITIONS)
		list(TRANSFORM sentry_defs REPLACE "^_WIN32_WINNT=.*" "_WIN32_WINNT=0x0601")
		if(NOT "_WIN32_WINNT=0x0601" IN_LIST sentry_defs)
			message(FATAL_ERROR "sentry no longer defines _WIN32_WINNT on its target. Update the Windows 7 override.")
		endif()
		set_target_properties(sentry PROPERTIES COMPILE_DEFINITIONS "${sentry_defs}")
		unset(sentry_defs)
	endif()

	foreach(target IN LISTS zc_targets)
		target_link_libraries(${target} PRIVATE sentry)
		target_compile_definitions(${target} PRIVATE HAS_SENTRY)
		# Only official builds report to Sentry. Others (like CI builds) link it, but never start it.
		if(ZC_OFFICIAL)
			target_compile_definitions(${target} PRIVATE ZC_SENTRY_REPORTING)
		endif()
	endforeach()

	list(APPEND ZC_INSTALL_TARGETS crashpad_handler)
	if(WIN32)
		# Windows Error Reporting module; crashpad loads it from next to the handler.
		list(APPEND ZC_INSTALL_TARGETS crashpad_wer)
	endif()
endif()

# See docs/versioning.md
set(gen_version_header_deps scripts/generate_version_header.py)
find_program(GIT_EXECUTABLE NAMES git)
if(GIT_EXECUTABLE AND IS_DIRECTORY "${CMAKE_SOURCE_DIR}/.git")
	execute_process(
        COMMAND "${GIT_EXECUTABLE}" rev-parse --git-dir
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        OUTPUT_VARIABLE GIT_DIR
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET
    )
	list(APPEND gen_version_header_deps
		"${CMAKE_CURRENT_SOURCE_DIR}/${GIT_DIR}/HEAD"
		"${CMAKE_CURRENT_SOURCE_DIR}/${GIT_DIR}/refs/tags"
        "${CMAKE_CURRENT_SOURCE_DIR}/${GIT_DIR}/index"
	)
endif()
add_custom_command(
	COMMAND ${PYTHON} ${CMAKE_CURRENT_SOURCE_DIR}/scripts/generate_version_header.py --version "${ZC_VERSION}"
	OUTPUT ${CMAKE_CURRENT_SOURCE_DIR}/src/base/version_header.h
	DEPENDS ${gen_version_header_deps}
	COMMENT "Generating src/base/version_header.h ..."
)
add_custom_target(generate_version_header DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/base/version_header.h)
add_dependencies(base generate_version_header)

if(RELEASE_PLATFORM)
	foreach(target IN LISTS zc_targets)
		target_compile_definitions(${target} PRIVATE RELEASE_PLATFORM="${RELEASE_PLATFORM}")
	endforeach()
endif()

if(RELEASE_CHANNEL)
	foreach(target IN LISTS zc_targets)
		target_compile_definitions(${target} PRIVATE RELEASE_CHANNEL="${RELEASE_CHANNEL}")
	endforeach()
endif()

if(REPO)
	foreach(target IN LISTS zc_targets)
		target_compile_definitions(${target} PRIVATE REPO="${REPO}")
	endforeach()
endif()

if(WANT_FUZZ)
	foreach(target IN LISTS zc_targets)
		target_compile_definitions(${target} PRIVATE ZC_FUZZ)
	endforeach()
	target_link_libraries(zplayer PRIVATE ${LIBFUZZER_NO_MAIN})
endif()

if (WIN32)
	list(APPEND zc_targets zconsole zstandalone)
	add_dependencies(zplayer zconsole)
endif()

if (MSVC)
	foreach(target IN LISTS zc_targets)
		# Yes MSVC, we want C++ 20 features. https://devblogs.microsoft.com/cppblog/announcing-full-support-for-a-c-c-conformant-preprocessor-in-msvc/
		target_compile_options(${target} PRIVATE /Zc:preprocessor)
	endforeach()
endif()

if(USE_PCH)
	if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
		# Embed no timestamp in the PCH so ccache can cache compilations that
		# use it (requires ccache sloppiness = pch_defines,time_macros).
		add_compile_options(-Xclang -fno-pch-timestamp)
	endif()
	# The C++ PCH is incompatible with Objective-C++.
	set_source_files_properties(src/zalleg/zalleg_osx.mm PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
	foreach(target IN LISTS zc_targets)
		target_precompile_headers(${target}
			PRIVATE
				<algorithm>
				<cassert>
				<cctype>
				<cmath>
				<cstdarg>
				<cstdint>
				<cstdio>
				<cstdlib>
				<cstring>
				<functional>
				<map>
				<memory>
				<optional>
				<set>
				<sstream>
				<string>
				<string_view>
				<utility>
				<vector>
		)
	endforeach()
endif()

foreach(target IN LISTS zc_targets)
	if(MSVC)
		target_compile_definitions(${target} PRIVATE __STDC_LIMIT_MACROS)
		if(WANT_ERROR_CHECKING)
			# TODO: set /W2 higher.
			target_compile_options(${target} PRIVATE /W2 /WX ${zc_msvc_errors})
		endif()
	endif()

	if(WANT_ERROR_CHECKING AND CMAKE_C_COMPILER_ID MATCHES "Clang" AND NOT EMSCRIPTEN)
		target_compile_options(${target} PRIVATE -Wall)
		# Uncomment to autofix. Only works for clang. When done, comment this line out again.
		# target_compile_options(${target} PRIVATE -ferror-limit=10000 -Wno-everything ${zc_clang_errors} "SHELL:-Xclang -fix-what-you-can" "SHELL:-Xclang -fixit-recompile")
		target_compile_options(${target} PRIVATE ${zc_clang_errors})
	endif()
	if(WANT_ERROR_CHECKING AND CMAKE_C_COMPILER_ID MATCHES "GNU")
		target_compile_options(${target} PRIVATE -Wall ${zc_gcc_errors})
	endif()
endforeach()

# A function that is only used in its own file must be static, and any other must be declared in a
# header. Otherwise, when its callers move to another file they can silently call something else with
# the same name instead (once it is static, -Wunused-function reports it). The warning can't tell if
# the declaration is in a header: one by hand in the same file also satisfies it.
# TODO: turn this on for the rest of the code.
if(WANT_ERROR_CHECKING AND CMAKE_CXX_COMPILER_ID MATCHES "Clang" AND NOT EMSCRIPTEN)
	file(GLOB_RECURSE zc_player_sources CONFIGURE_DEPENDS src/zc/*.cpp)
	# The entry points of tests are declared where they are called, in src/zc/commands.cpp.
	list(FILTER zc_player_sources EXCLUDE REGEX "_test\\.cpp$")
	set_property(SOURCE ${zc_player_sources}
		APPEND PROPERTY COMPILE_OPTIONS -Werror=missing-prototypes)
endif()

# Disable warnings for generated file.
if(WIN32)
	set_source_files_properties(src/parser/lex.yy.cpp PROPERTIES COMPILE_FLAGS /W0)
else()
	set_source_files_properties(src/parser/lex.yy.cpp PROPERTIES COMPILE_FLAGS -Wno-everything)
endif()

# Add some targets for running replay tests.
# TODO: Visual Studio can't cancel custom commands from CMake
# https://gitlab.kitware.com/cmake/cmake/-/issues/25183
# https://stackoverflow.com/q/43364914
function (create_replay_tests_target target_name)
	list(SUBLIST ARGV 1 -1 command_args)
	add_custom_command(
		USES_TERMINAL
		COMMAND ${PYTHON} -Xutf8 ${CMAKE_CURRENT_SOURCE_DIR}/tests/run_replay_tests.py --no-emoji --build_folder "${BUILD_FOLDER}" ${command_args}
		OUTPUT ${target_name}.stamp
	)
	add_custom_target(${target_name} DEPENDS ${target_name}.stamp zplayer)
	set_source_files_properties(${target_name}.stamp PROPERTIES SYMBOLIC 1)
endfunction()

# Run everything.
create_replay_tests_target(run_replay_tests_all --assert)
# Run just the short ones.
create_replay_tests_target(run_replay_tests_basic --assert --filter playground --filter classic_1st.zplay --filter dark)
# Don't use jit, just because there is lots of overhead to compilation that will make it a waste when
# running just a few seconds.
create_replay_tests_target(run_replay_tests_all_1s --assert --no-jit --max_duration 1)
create_replay_tests_target(run_replay_tests_all_10s --assert --no-jit --max_duration 10)
create_replay_tests_target(run_replay_tests_all_100s --assert --no-jit --max_duration 100)

if(EMSCRIPTEN)
	add_subdirectory(web)
endif()

add_subdirectory(packaging)

#############################################################
# Visual Studio
#############################################################

if(CMAKE_GENERATOR MATCHES "Visual Studio")
	# "Edit and Continue" functionality
	set(CMAKE_CXX_FLAGS_DEBUG "${CMAKE_CXX_FLAGS_DEBUG} /ZI")
	set(CMAKE_SHARED_LINKER_FLAGS "${CMAKE_SHARED_LINKER_FLAGS} /SAFESEH:NO")
	set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} /SAFESEH:NO")

	set_property(DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR} PROPERTY VS_STARTUP_PROJECT zeditor)

	# Configure "Debug" option in VS to use the correct working directory, otherwise it fails to load zc configuration files
	set_property(TARGET ${zc_targets} PROPERTY VS_DEBUGGER_WORKING_DIRECTORY "$(ProjectDir)$(Configuration)")

	# Organize into folders
	set_property(GLOBAL PROPERTY USE_FOLDERS ON)
	set_target_properties(zplayer zeditor zscript zlauncher package_zc PROPERTIES FOLDER "")
	if(BUILD_ZUPDATER)
		set_target_properties(zupdater package_zc PROPERTIES FOLDER "")
	endif()
	set_target_properties(run_replay_tests_all run_replay_tests_basic run_replay_tests_all_1s run_replay_tests_all_10s run_replay_tests_all_100s PROPERTIES FOLDER "Replay Tests")
	set_target_properties(base core zalleg zcgui PROPERTIES FOLDER "Our Libraries")
	set_target_properties(scc worker_pool zcsound zasm zcsound PROPERTIES FOLDER "Components")
	get_target_property(gme_target gme::gme ALIASED_TARGET)
	set_target_properties(${gme_target} PROPERTIES FOLDER Sound)
	set_target_properties(allegro allegro_audio allegro_acodec allegro_image allegro_font allegro_memfile allegro_main allegro_primitives allegro_dialog allegro-legacy al5img algif alpng PROPERTIES FOLDER Allegro)
	set_target_properties(zconsole zconsolelogger PROPERTIES FOLDER ZConsole)
	if(WANT_SENTRY)
		set_target_properties(crashpad_client crashpad_compat crashpad_getopt crashpad_handler crashpad_handler_lib crashpad_minidump crashpad_snapshot crashpad_tools crashpad_util crashpad_zlib mini_chromium sentry PROPERTIES FOLDER Sentry)
	endif()

	# Put everything else in "Other" folder
	function(get_all_targets var)
		set(targets)
		get_all_targets_recursive(targets ${CMAKE_CURRENT_SOURCE_DIR})
		set(${var} ${targets} PARENT_SCOPE)
	endfunction()

	macro(get_all_targets_recursive targets dir)
		get_property(subdirectories DIRECTORY ${dir} PROPERTY SUBDIRECTORIES)
		foreach(subdir ${subdirectories})
			get_all_targets_recursive(${targets} ${subdir})
		endforeach()

		get_property(current_targets DIRECTORY ${dir} PROPERTY BUILDSYSTEM_TARGETS)
		list(APPEND ${targets} ${current_targets})
	endmacro()

	get_all_targets(all_targets)
	foreach(target IN LISTS all_targets)
		get_property(folder_set TARGET ${target} PROPERTY FOLDER SET)
		if(NOT folder_set)
			set_target_properties(${target} PROPERTIES FOLDER Other)
		endif()
	endforeach()

	# The sound system has a known memory issue, so for now set the default debugging args to disable sound.
	set_property(TARGET ${zc_targets} PROPERTY VS_DEBUGGER_COMMAND_ARGUMENTS "$<$<CONFIG:ASAN>:-s>")
endif()

# Without this, the ASAN config on Windows won't place libcurl/zlib dlls in the right place.
if(CURL_FOUND AND WIN32 AND (DEFINED VCPKG_TOOLCHAIN_FILE OR DEFINED VCPKG_TARGET_TRIPLET))
	# Figure out where vcpkg put the debug dlls.
	get_target_property(CURL_DEBUG_DLL CURL::libcurl IMPORTED_LOCATION_DEBUG)

	# If the property returns the .lib (common on Windows), we need to swap extensions
	# or just assume the standard vcpkg layout.
	# Standard vcpkg layout is safest:
	get_filename_component(VCPKG_DEBUG_BIN_DIR "${CURL_DEBUG_DLL}" DIRECTORY)

	# Add a manual copy command for the Asan config.
	foreach(target ${zc_apps})
		add_custom_command(TARGET ${target} POST_BUILD
			COMMAND $<$<CONFIG:Asan>:${CMAKE_COMMAND}> -E copy_if_different
				"${VCPKG_DEBUG_BIN_DIR}/libcurl-d.dll"
				"${VCPKG_DEBUG_BIN_DIR}/zlibd1.dll"
				"$<TARGET_FILE_DIR:zplayer>"
			COMMENT "Manually copying vcpkg Debug DLLs for Asan build"
		)
	endforeach()
endif()
