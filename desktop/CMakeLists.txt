cmake_minimum_required(VERSION 3.24)

project(ClearPhone VERSION 0.18.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

find_package(Qt6 6.8 REQUIRED COMPONENTS
    Core
    Gui
    Network
    Multimedia
    Quick
    QuickControls2
    Test
    Widgets
)

qt_standard_project_setup(REQUIRES 6.8)

set(CLEARPHONE_FFMPEG_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/third_party/ffmpeg")
set(CLEARPHONE_FFMPEG_INCLUDE "${CLEARPHONE_FFMPEG_ROOT}/include")
set(CLEARPHONE_FFMPEG_LIB "${CLEARPHONE_FFMPEG_ROOT}/lib")

add_library(clearphone_core STATIC
    src/PcMedia.cpp
    src/PcInput.cpp
    src/AppController.cpp
    src/AppController.h
    src/CryptoIdentity.cpp
    src/CryptoIdentity.h
    src/DeviceStore.cpp
    src/DeviceStore.h
    src/ViewerAspect.cpp
    src/ViewerAspect.h
    src/DirectAudio.cpp
    src/DirectAudio.h
    src/DirectController.cpp
    src/DirectController.h
    src/DirectRate.h
    src/DirectKeyboard.cpp
    src/DirectKeyboard.h
    src/MirrorSession.cpp
    src/MirrorSession.h
    src/Protocol.cpp
    src/Protocol.h
    src/VideoDecoder.cpp
    src/VideoDecoder.h
    third_party/qrcodegen/qrcodegen.cpp
)

qt_add_resources(clearphone_core "direct_refresh"
    PREFIX "/clearphone"
    BASE "res"
    FILES res/prepare-refresh.sh
)

target_include_directories(clearphone_core
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
        "${CLEARPHONE_FFMPEG_INCLUDE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party/qrcodegen"
)

target_link_libraries(clearphone_core
    PUBLIC
        Qt6::Core
        Qt6::Gui
        Qt6::Network
        Qt6::Multimedia
        "${CLEARPHONE_FFMPEG_LIB}/avcodec.lib"
        "${CLEARPHONE_FFMPEG_LIB}/avutil.lib"
        "${CLEARPHONE_FFMPEG_LIB}/swscale.lib"
        "${CLEARPHONE_FFMPEG_LIB}/swresample.lib"
)

if(WIN32)
    target_link_libraries(clearphone_core PUBLIC wtsapi32 d3d11 dxgi winmm bcrypt crypt32 user32 dwmapi shell32 comctl32 ole32)
    target_compile_definitions(clearphone_core PUBLIC NOMINMAX WIN32_LEAN_AND_MEAN)
    qt_add_executable(ClearPhoneNative WIN32
        src/native/main.cpp
        src/native/Audio.cpp src/native/Audio.h
        src/native/Video.cpp src/native/Video.h
        src/native/Renderer.cpp src/native/Renderer.h
        src/native/Wire.h
    )
    target_link_libraries(ClearPhoneNative PRIVATE clearphone_core d3d11 dxgi d3dcompiler)
endif()

qt_add_executable(ClearPhone WIN32
    src/main.cpp
    src/PcHost.cpp src/PcHost.h
    src/QrImageProvider.cpp
    src/QrImageProvider.h
    src/VideoItem.cpp
    src/VideoItem.h
    src/WindowHotkey.cpp
    src/WindowHotkey.h
    res/clearphone.rc
)

qt_add_resources(ClearPhone "clearphone_icons"
    PREFIX "/clearphone"
    BASE "res"
    FILES
        res/clearphone.png
        res/clearphone-32.png
        res/clearphone-16.png
)

target_link_libraries(ClearPhone PRIVATE
    clearphone_core
    Qt6::Quick
    Qt6::QuickControls2
    Qt6::Widgets
)

qt_add_qml_module(ClearPhone
    URI ClearPhone
    VERSION 1.0
    QML_FILES
        qml/Main.qml
        qml/DirectDock.qml
        qml/CpButton.qml
        qml/CpCombo.qml
        qml/CpField.qml
        qml/CpCheck.qml
        qml/CpToggle.qml
        qml/CpSegmented.qml
        qml/CpChipRuler.qml
        qml/SectionTitle.qml
        qml/SetupView.qml
        qml/ViewerGlyph.qml
        qml/VideoFrame.qml
)

set_target_properties(ClearPhone PROPERTIES
    OUTPUT_NAME "ClearPhone"
    WIN32_EXECUTABLE TRUE
)
if(WIN32)
    add_dependencies(ClearPhone ClearPhoneNative)
endif()

enable_testing()
if(WIN32)
    add_executable(SyntheticAdb tests/SyntheticAdb.cpp)
endif()
add_executable(ClearPhoneTests
    src/WindowHotkey.cpp
    src/WindowHotkey.h
    src/VideoItem.cpp
    tests/tst_clearphone.cpp
)
if(WIN32)
    add_dependencies(ClearPhoneTests ClearPhoneNative SyntheticAdb)
endif()
target_link_libraries(ClearPhoneTests PRIVATE
    clearphone_core
    Qt6::Test
    Qt6::Widgets
    Qt6::Quick
)
target_compile_definitions(ClearPhoneTests PRIVATE
    CLEARPHONE_QML_DIR="${CMAKE_CURRENT_SOURCE_DIR}/qml"
)
add_test(NAME ClearPhoneTests COMMAND ClearPhoneTests)
