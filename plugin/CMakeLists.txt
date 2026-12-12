cmake_minimum_required(VERSION 3.22)
# Numéro de version : donné par GitHub Actions (0.3.x). 0.1.0 = compilé à la main, jamais mis à jour tout seul.
set(LH_VERSION "$ENV{LH_VERSION}")
if(NOT LH_VERSION)
    set(LH_VERSION 0.1.0)
endif()
project(localHeart VERSION ${LH_VERSION} LANGUAGES C CXX)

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
    option(LH_INSTALL "Copier le plugin dans ~/Library après la compilation" ON)
    set(LH_COPY ${LH_INSTALL})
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
        Resources/device_localHeart.py)
set_target_properties(lh_assets PROPERTIES POSITION_INDEPENDENT_CODE ON)

target_sources(localHeart PRIVATE
    Source/PluginProcessor.cpp
    Source/TrackEngine.cpp
    Source/PluginEditor.cpp
    Source/PianoRoll.cpp
    Source/EditorParts.cpp
    Source/Session.cpp
    Source/Updater.cpp
    Source/PluginLibrary.cpp
    Source/LoopRenderer.cpp
    Source/Workspace.cpp
    Source/Playlist.cpp
    Source/ChannelRack.cpp
    Source/Bars.cpp
    Source/RollPanel.cpp
    Source/InstrumentPanel.cpp
    Source/SettingsPanel.cpp
    Source/SessionMix.cpp
    Source/SampleStore.cpp
    Source/BuiltinFx.cpp
    Source/MixerEngine.cpp
    Source/ProcessorMix.cpp
    Source/MixerView.cpp
    Source/ProcessorImport.cpp
    Source/BrowserIndex.cpp
    Source/BrowserView.cpp
    Source/FlBridge.cpp
    Source/FlLinkPage.cpp
    Source/ColourPalette.cpp
    Source/AudioInput.cpp
    Source/AudioPage.cpp
    Source/RecPanel.cpp
    Source/Sampler.cpp
    Source/FstPreset.cpp)

if(APPLE)
    target_sources(localHeart PRIVATE Source/WebSocketClient_mac.mm Source/HostWindow_mac.mm)
    target_link_libraries(localHeart PRIVATE "-framework Foundation")
elseif(WIN32)
    target_sources(localHeart PRIVATE Source/WebSocketClient_win.cpp Source/HostWindow_win.cpp)
    target_compile_options(localHeart PRIVATE /utf-8)
    target_link_libraries(localHeart PRIVATE winhttp)

    # Petit programme qui attend la fermeture de FL puis lance l'installateur de la nouvelle version
    add_executable(localHeart-update WIN32 Tools/update_win.cpp)
    target_compile_options(localHeart-update PRIVATE /utf-8)
    target_compile_definitions(localHeart-update PRIVATE UNICODE _UNICODE)
    target_link_libraries(localHeart-update PRIVATE rstrtmgr shell32 user32)
    set_target_properties(localHeart-update PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/$<CONFIG>")
endif()

target_compile_definitions(localHeart PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_USE_MP3AUDIOFORMAT=1
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_PLUGINHOST_VST3=1
    JUCE_PLUGINHOST_AU=1
    JUCE_DISPLAY_SPLASH_SCREEN=0
    # Mac : sans ça, macOS fusionne les petites zones à redessiner (compteur, vu-mètres, tête de lecture)
    # en un grand rectangle, et toute la fenêtre est redessinée 30 fois par seconde pendant la lecture.
    JUCE_COREGRAPHICS_RENDER_WITH_MULTIPLE_PAINT_CALLS=1)

target_link_libraries(localHeart
    PRIVATE
        lh_assets
        juce::juce_audio_utils
        juce::juce_audio_processors
        juce::juce_dsp
        juce::juce_cryptography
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
    target_compile_definitions(lhtest PRIVATE $<TARGET_PROPERTY:localHeart,COMPILE_DEFINITIONS>
                                         LH_TESTS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/Tests")
    target_link_libraries(lhtest PRIVATE localHeart)
endif()
