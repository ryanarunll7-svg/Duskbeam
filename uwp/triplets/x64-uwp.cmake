# vcpkg's community x64-uwp triplet plus the two changes below. Used through VCPKG_OVERLAY_TRIPLETS.
set(VCPKG_TARGET_ARCHITECTURE x64)
set(VCPKG_CRT_LINKAGE dynamic)
set(VCPKG_LIBRARY_LINKAGE dynamic)

set(VCPKG_CMAKE_SYSTEM_NAME WindowsStore)
set(VCPKG_CMAKE_SYSTEM_VERSION 10.0)

# Only the Release libraries are packaged.
set(VCPKG_BUILD_TYPE release)

# FFmpeg's build runs a helper (mscl.exe) on this PC. It needs the desktop C runtime, which the UWP
# environment leaves out of LIB. Added last, so UWP code still finds the UWP libraries first.
if(PORT STREQUAL "ffmpeg" AND DEFINED ENV{VCToolsInstallDir})
  set(ENV{LIB} "$ENV{LIB};$ENV{VCToolsInstallDir}lib\\x64")
endif()
