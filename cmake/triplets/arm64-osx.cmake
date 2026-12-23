# vcpkg's own arm64-osx triplet, plus the minimum macOS version. Without it the libraries are built for the
# version of the Mac that builds them. Keep it the same as CMAKE_OSX_DEPLOYMENT_TARGET in CMakeLists.txt.
set(VCPKG_TARGET_ARCHITECTURE arm64)
set(VCPKG_CRT_LINKAGE dynamic)
set(VCPKG_LIBRARY_LINKAGE static)

set(VCPKG_CMAKE_SYSTEM_NAME Darwin)
set(VCPKG_OSX_ARCHITECTURES arm64)
set(VCPKG_OSX_DEPLOYMENT_TARGET 11.0)
