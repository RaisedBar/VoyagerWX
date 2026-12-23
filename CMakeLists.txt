# Cross-platform build for the Voyager Editor.
#
#   macOS:   cmake --preset macos-xcode        -> build/macos-xcode/VoyagerEditor.xcodeproj
#   Windows: cmake --preset windows-vs2022     -> build/windows-vs2022/VoyagerEditor.sln
#            (the hand-maintained VoyagerEditor.sln in the repository root also works)
#
# Dependencies (wxWidgets, RtMidi) come from vcpkg in manifest mode (vcpkg.json); the presets
# use $env{VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake as the toolchain file.

cmake_minimum_required(VERSION 3.21)

project(VoyagerEditor VERSION 0.1.0 LANGUAGES CXX)
if(APPLE)
    enable_language(OBJCXX)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_OBJCXX_STANDARD 20)
set(CMAKE_OBJCXX_STANDARD_REQUIRED ON)
if(APPLE AND NOT CMAKE_OSX_DEPLOYMENT_TARGET)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version" FORCE)
endif()

option(VY_TABLE_USE_DATAVIEW "Use the wxDataViewCtrl table backend on Windows too (testing only)" OFF)

find_package(wxWidgets CONFIG REQUIRED)
find_package(rtmidi CONFIG REQUIRED)

# Warnings
if(MSVC)
    set(VY_WARNINGS /W4 /utf-8 /permissive- /Zc:__cplusplus)
else()
    set(VY_WARNINGS -Wall -Wextra -Wno-unused-parameter)
endif()

# ---- Core library (no GUI) -------------------------------------------------------------
add_library(VoyagerCore STATIC
    src/core/Params.cpp        src/core/Params.h
    src/core/Preset.cpp        src/core/Preset.h
    src/core/EditHistory.cpp   src/core/EditHistory.h
    src/core/SoundTools.cpp    src/core/SoundTools.h
    src/core/SysEx.cpp         src/core/SysEx.h
    src/core/Library.cpp       src/core/Library.h
    src/core/TransferQueue.cpp src/core/TransferQueue.h
    src/core/TransferReport.cpp src/core/TransferReport.h
    src/core/MidiIO.cpp        src/core/MidiIO.h
    src/core/Connection.cpp    src/core/Connection.h
    src/core/PortMatch.cpp     src/core/PortMatch.h
)
target_include_directories(VoyagerCore PUBLIC src/core)
target_link_libraries(VoyagerCore PUBLIC RtMidi::rtmidi)
target_compile_options(VoyagerCore PRIVATE ${VY_WARNINGS})
if(WIN32)
    target_compile_definitions(VoyagerCore PUBLIC NOMINMAX UNICODE _UNICODE)
endif()

# ---- Tests ----------------------------------------------------------------------------
enable_testing()
add_executable(VoyagerTests tests/Tests.cpp)
target_link_libraries(VoyagerTests PRIVATE VoyagerCore)
target_compile_options(VoyagerTests PRIVATE ${VY_WARNINGS})
add_test(NAME core COMMAND VoyagerTests)

# ---- GUI application ------------------------------------------------------------------
set(APP_SOURCES
    src/app/App.cpp                src/app/App.h
    src/app/AppContext.h
    src/app/MainFrame.cpp          src/app/MainFrame.h
    src/app/ContextHelp.cpp        src/app/ContextHelp.h
    src/app/HelpTexts.cpp
    src/app/EditorPanel.cpp        src/app/EditorPanel.h
    src/app/ParamControls.cpp      src/app/ParamControls.h
    src/app/EnvelopeView.cpp       src/app/EnvelopeView.h
    src/app/LibrarianPanel.cpp     src/app/LibrarianPanel.h
    src/app/MidiSettingsDialog.cpp src/app/MidiSettingsDialog.h
    src/app/AllParamsGrid.cpp      src/app/AllParamsGrid.h
    src/app/TableView.cpp          src/app/TableView.h
    src/app/ConnectionStore.cpp    src/app/ConnectionStore.h
    src/app/ChangeAnnouncer.cpp    src/app/ChangeAnnouncer.h
    src/app/Accessibility.h
    src/app/AccessibleNotebook.cpp src/app/AccessibleNotebook.h
)
# Operating-system specific sources.
if(WIN32)
    list(APPEND APP_SOURCES src/app/Accessibility_msw.cpp src/app/Announce_msw.cpp src/app/VoyagerEditor.rc)
elseif(APPLE)
    list(APPEND APP_SOURCES src/app/Accessibility_mac.mm)
else()
    list(APPEND APP_SOURCES src/app/Accessibility_generic.cpp)
endif()

add_executable(VoyagerEditor WIN32 MACOSX_BUNDLE ${APP_SOURCES})
target_link_libraries(VoyagerEditor PRIVATE VoyagerCore wx::core wx::base wx::wxxml wx::webview)
target_compile_options(VoyagerEditor PRIVATE $<$<COMPILE_LANGUAGE:CXX>:${VY_WARNINGS}>)
if(VY_TABLE_USE_DATAVIEW)
    target_compile_definitions(VoyagerEditor PRIVATE VY_TABLE_USE_DATAVIEW)
endif()

if(WIN32)
    target_link_libraries(VoyagerEditor PRIVATE oleacc uiautomationcore)
    # The application manifest (DPI awareness, common controls v6) comes from wx/msw/wx.rc.
    target_link_options(VoyagerEditor PRIVATE /MANIFEST:NO)
    # wxWebView's Edge backend (F1 help) loads WebView2Loader.dll at run time, so vcpkg's
    # automatic DLL deployment does not copy it.
    set(APP_WEBVIEW2_LOADER "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/$<$<CONFIG:Debug>:debug/>bin/WebView2Loader.dll")
    add_custom_command(TARGET VoyagerEditor POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${APP_WEBVIEW2_LOADER}" "$<TARGET_FILE_DIR:VoyagerEditor>"
        COMMENT "Copying WebView2Loader.dll")
elseif(APPLE)
    target_link_libraries(VoyagerEditor PRIVATE "-framework AppKit")
    # The bundle identifier must not change after a release: macOS ties settings and permissions to it.
    set_target_properties(VoyagerEditor PROPERTIES
        MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/cmake/Info.plist.in"
        MACOSX_BUNDLE_GUI_IDENTIFIER "net.raisedbar.voyager-editor"
        MACOSX_BUNDLE_BUNDLE_NAME "Voyager Editor"
        MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
        MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
        XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER "net.raisedbar.voyager-editor"
        XCODE_ATTRIBUTE_CLANG_ENABLE_OBJC_ARC "NO"
        XCODE_ATTRIBUTE_CODE_SIGN_IDENTITY "-"   # ad-hoc signing for local builds
    )
endif()

# Make the editor the default target in Visual Studio / Xcode.
set_property(DIRECTORY PROPERTY VS_STARTUP_PROJECT VoyagerEditor)
