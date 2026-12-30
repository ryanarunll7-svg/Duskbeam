cmake_minimum_required(VERSION 3.24)
# Must be set before project(), where vcpkg installs the libraries.
set(VCPKG_OVERLAY_TRIPLETS "${CMAKE_CURRENT_SOURCE_DIR}/triplets")
if(CMAKE_TOOLCHAIN_FILE MATCHES "vcpkg\\.cmake$")
  # FFmpeg's hardware H.264 decoding ignores all but the first 32 slices of a picture, which leaves the bottom
  # green. Use vcpkg's own FFmpeg recipe with one more patch that raises the limit.
  get_filename_component(VCPKG_FFMPEG "${CMAKE_TOOLCHAIN_FILE}/../../../ports/ffmpeg" ABSOLUTE)
  set(FFMPEG_PORT "${CMAKE_BINARY_DIR}/ports/ffmpeg")
  file(COPY "${VCPKG_FFMPEG}" "${CMAKE_CURRENT_SOURCE_DIR}/patches/ffmpeg-more-h264-slices.patch" DESTINATION "${CMAKE_BINARY_DIR}/ports")
  file(RENAME "${CMAKE_BINARY_DIR}/ports/ffmpeg-more-h264-slices.patch" "${FFMPEG_PORT}/ffmpeg-more-h264-slices.patch")
  file(READ "${FFMPEG_PORT}/portfile.cmake" FFMPEG_RECIPE)
  string(REPLACE "    PATCHES\n" "    PATCHES\n        ffmpeg-more-h264-slices.patch\n" FFMPEG_PATCHED "${FFMPEG_RECIPE}")
  if(FFMPEG_PATCHED STREQUAL FFMPEG_RECIPE)
    message(FATAL_ERROR "The FFmpeg recipe changed, so the slice patch could not be added.")
  endif()
  file(WRITE "${FFMPEG_PORT}/portfile.cmake" "${FFMPEG_PATCHED}")
  set(VCPKG_OVERLAY_PORTS "${CMAKE_BINARY_DIR}/ports")
endif()
project(chiaki_xbox VERSION 1.10.1 LANGUAGES C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_EXTENSIONS ON)
set(CMAKE_CXX_STANDARD 20)
set(ROOT "${CMAKE_CURRENT_SOURCE_DIR}/..")
set(LIB "${ROOT}/lib")
set(TP "${ROOT}/third-party")
set(GEN "${CMAKE_CURRENT_BINARY_DIR}/gen")
file(MAKE_DIRECTORY "${GEN}/chiaki")

if(CMAKE_SYSTEM_NAME STREQUAL "WindowsStore")
  # Visual Studio has no ClangCL toolset for UWP, so Ninja is used and these are not added for us.
  add_compile_definitions(WINAPI_FAMILY=WINAPI_FAMILY_APP _WIN32_WINNT=0x0A00 UNICODE _UNICODE
    # The SDK's VCLibs package is older than the compiler. Without this, the first std::mutex lock crashes.
    _DISABLE_CONSTEXPR_MUTEX_CONSTRUCTOR)
  add_link_options(/APPCONTAINER)
endif()

find_package(Python3 REQUIRED COMPONENTS Interpreter)
find_package(OpenSSL REQUIRED)
find_package(Threads REQUIRED)
if(WIN32)
  find_package(Opus CONFIG REQUIRED)
  set(OPUS_TARGET Opus::opus)
  find_package(FFMPEG REQUIRED)   # provided by vcpkg
else()
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(OPUS REQUIRED IMPORTED_TARGET opus)
  set(OPUS_TARGET PkgConfig::OPUS)
  pkg_check_modules(FFMPEG REQUIRED libavcodec libavutil)
endif()

# Protobuf: grpc_tools ships protoc, so no separate protoc install is needed.
add_custom_command(
  OUTPUT "${GEN}/takion.pb.c" "${GEN}/takion.pb.h"
  COMMAND ${Python3_EXECUTABLE} -m grpc_tools.protoc "-I${LIB}/protobuf" "-o${GEN}/takion.pb" "${LIB}/protobuf/takion.proto"
  COMMAND ${Python3_EXECUTABLE} "${TP}/nanopb/generator/nanopb_generator.py" -D "${GEN}" -I "${GEN}" "${GEN}/takion.pb"
  DEPENDS "${LIB}/protobuf/takion.proto"
  VERBATIM)

set(CHIAKI_LIB_ENABLE_OPUS 1)
set(CHIAKI_LIB_ENABLE_PI_DECODER 0)
set(CHIAKI_LIB_ENABLE_FFMPEG_DECODER 1)
configure_file("${LIB}/config.h.in" "${GEN}/chiaki/config.h")

# LAN-only subset of upstream lib/: no PSN holepunching (curl, json-c, miniupnpc, libevent).
set(CHIAKI_SOURCES
  common sock session thread base64 http log ctrl rpcrypt takion senkusha streamconnection
  ecdh launchspec random gkcrypt audio audioreceiver audiosender videoreceiver frameprocessor
  packetstats discovery congestioncontrol stoppipe reorderqueue discoveryservice feedback
  feedbacksender controller takionsendbuffer time fec regist opusdecoder opusencoder
  orientation bitstream ffmpegdecoder remote/rudp remote/rudpsendbuffer)
list(TRANSFORM CHIAKI_SOURCES PREPEND "${LIB}/src/")
list(TRANSFORM CHIAKI_SOURCES APPEND ".c")

add_library(chiaki_core STATIC
  ${CHIAKI_SOURCES}
  core/holepunch_stub.c
  "${GEN}/takion.pb.c"
  "${TP}/nanopb/pb_common.c" "${TP}/nanopb/pb_encode.c" "${TP}/nanopb/pb_decode.c"
  "${TP}/gf-complete/src/gf.c" "${TP}/gf-complete/src/gf_wgen.c" "${TP}/gf-complete/src/gf_w4.c"
  "${TP}/gf-complete/src/gf_w8.c" "${TP}/gf-complete/src/gf_w16.c" "${TP}/gf-complete/src/gf_w32.c"
  "${TP}/gf-complete/src/gf_w64.c" "${TP}/gf-complete/src/gf_w128.c" "${TP}/gf-complete/src/gf_rand.c"
  "${TP}/gf-complete/src/gf_general.c" "${TP}/gf-complete/src/gf_cpu.c"
  "${TP}/jerasure/src/galois.c" "${TP}/jerasure/src/jerasure.c" "${TP}/jerasure/src/reed_sol.c"
  "${TP}/jerasure/src/cauchy.c" "${TP}/jerasure/src/liberation.c")

target_include_directories(chiaki_core PUBLIC
  "${LIB}/include" "${GEN}" "${TP}/nanopb" "${TP}/jerasure/include" "${TP}/gf-complete/include"
  ${FFMPEG_INCLUDE_DIRS})
target_compile_definitions(chiaki_core PUBLIC
  CHIAKI_DISABLE_REMOTE PB_C99_STATIC_ASSERT
  CHIAKI_VERSION_MAJOR=1 CHIAKI_VERSION_MINOR=10 CHIAKI_VERSION_PATCH=1 CHIAKI_VERSION="1.10.1")
if(WIN32)
  target_compile_definitions(chiaki_core PUBLIC WIN32_LEAN_AND_MEAN NOMINMAX _CRT_SECURE_NO_WARNINGS _WINSOCK_DEPRECATED_NO_WARNINGS)
  target_link_directories(chiaki_core PUBLIC ${FFMPEG_LIBRARY_DIRS})
  target_link_libraries(chiaki_core PUBLIC ws2_32 bcrypt)
else()
  target_compile_definitions(chiaki_core PUBLIC _GNU_SOURCE)
  target_link_libraries(chiaki_core PUBLIC m)
endif()
target_link_libraries(chiaki_core PUBLIC OpenSSL::Crypto ${OPUS_TARGET} ${FFMPEG_LIBRARIES} Threads::Threads)

# Platform-independent app logic (unit tested on any OS)
add_library(app_logic STATIC src/config.cpp src/input.cpp)
target_link_libraries(app_logic PUBLIC chiaki_core)
target_include_directories(app_logic PUBLIC src)

if(CMAKE_SYSTEM_NAME STREQUAL "WindowsStore")
  # Shaders are compiled here, so the app does not depend on D3DCompiler_47.dll being on the console.
  find_program(FXC fxc REQUIRED)
  foreach(shader vs_main:vs_4_0 ps_main:ps_4_0)
    string(REPLACE ":" ";" shader "${shader}")
    list(GET shader 0 entry)
    list(GET shader 1 profile)
    add_custom_command(
      OUTPUT "${GEN}/${entry}.h"
      COMMAND "${FXC}" /nologo /O3 /T ${profile} /E ${entry} /Vn ${entry}_code /Fh "${GEN}/${entry}.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/shaders.hlsl"
      DEPENDS src/shaders.hlsl
      VERBATIM)
  endforeach()
  add_executable(ChiakiXbox WIN32 src/app.cpp src/renderer.cpp src/audio.cpp src/stream.cpp
    src/canvas.cpp src/ui.cpp
    "${GEN}/vs_main.h" "${GEN}/ps_main.h")
  target_link_libraries(ChiakiXbox PRIVATE app_logic windowsapp d3d11 dxguid dxgi d2d1 dwrite xaudio2)
  target_compile_options(ChiakiXbox PRIVATE /EHsc /bigobj)
else()
  enable_testing()
  add_executable(test_portable tests/test_portable.cpp)
  target_link_libraries(test_portable app_logic)
  add_test(NAME portable COMMAND test_portable)
endif()
