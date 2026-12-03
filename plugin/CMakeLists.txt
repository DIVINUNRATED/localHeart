cmake_minimum_required(VERSION 3.22)
project(localHeart VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "")
if(APPLE AND NOT CMAKE_OSX_ARCHITECTURES)
    set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "" FORCE)
endif()
if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG        8.0.17-security
    GIT_SHALLOW    ON)
FetchContent_MakeAvailable(JUCE)

set(LH_FORMATS VST3)
set(LH_COPY FALSE) # sous Windows, copier dans Program Files demande les droits admin
if(APPLE)
    list(APPEND LH_FORMATS AU)
    set(LH_COPY TRUE)
endif()

juce_add_plugin(localHeart
    COMPANY_NAME "localHeart"
    BUNDLE_ID "com.localheart.plugin"
    PLUGIN_MANUFACTURER_CODE Lhrt
    PLUGIN_CODE Lhr1
    FORMATS ${LH_FORMATS}
    PRODUCT_NAME "localHeart"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    VST3_CATEGORIES Instrument Synth
    AU_MAIN_TYPE kAudioUnitType_MusicDevice
    COPY_PLUGIN_AFTER_BUILD ${LH_COPY})

juce_add_binary_data(lh_assets
    HEADER_NAME BinaryData.h
    NAMESPACE BinaryData
    SOURCES
        Resources/Barlow-400.ttf
        Resources/Barlow-600.ttf
        Resources/BarlowCond-600.ttf
        Resources/VT323.ttf
        Resources/wings.png
        Resources/logo-hand.png)
set_target_properties(lh_assets PROPERTIES POSITION_INDEPENDENT_CODE ON)

target_sources(localHeart PRIVATE
    Source/PluginProcessor.cpp
    Source/TrackEngine.cpp
    Source/PluginEditor.cpp
    Source/PianoRoll.cpp
    Source/EditorParts.cpp
    Source/Modular.cpp
    Source/SoundDesign.cpp
    Source/Session.cpp
    Source/PluginLibrary.cpp
    Source/LoopRenderer.cpp)

if(APPLE)
    target_sources(localHeart PRIVATE Source/WebSocketClient_mac.mm)
    target_link_libraries(localHeart PRIVATE "-framework Foundation")
elseif(WIN32)
    target_sources(localHeart PRIVATE Source/WebSocketClient_win.cpp)
    target_compile_options(localHeart PRIVATE /utf-8)
    target_link_libraries(localHeart PRIVATE winhttp)
endif()

target_compile_definitions(localHeart PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_PLUGINHOST_VST3=1
    JUCE_PLUGINHOST_AU=1
    JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(localHeart
    PRIVATE
        lh_assets
        juce::juce_audio_utils
        juce::juce_audio_processors
        juce::juce_gui_extra
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# --- Banc de test (sans FL Studio) : cmake -DLH_BUILD_TESTS=ON ---
option(LH_BUILD_TESTS "Construire le banc de test lhtest" OFF)
if(LH_BUILD_TESTS)
    juce_add_console_app(lhtest PRODUCT_NAME "lhtest")
    target_sources(lhtest PRIVATE Tests/lhtest.cpp)
    # Utilise le code du plugin directement (sans recompiler JUCE une 2e fois)
    target_include_directories(lhtest PRIVATE $<TARGET_PROPERTY:localHeart,INCLUDE_DIRECTORIES>)
    target_compile_definitions(lhtest PRIVATE $<TARGET_PROPERTY:localHeart,COMPILE_DEFINITIONS>)
    target_link_libraries(lhtest PRIVATE localHeart)
endif()
