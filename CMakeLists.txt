cmake_minimum_required(VERSION 3.22)

project(BloomVerb VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "")

include(FetchContent)
FetchContent_Declare(
    juce
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG        9.0.6
    GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(juce)

# Install the built plugins into the user's plug-in folders after each build. CI turns this off,
# so a CI build never replaces the copy installed for listening.
option(BLOOMVERB_COPY_PLUGIN "Copy the plugins into the system plug-in folders after building" ON)

# Plug-ins only (no standalone app). AU is macOS-only; Windows and Linux build VST3.
if(APPLE)
    set(BLOOMVERB_FORMATS VST3 AU)
else()
    set(BLOOMVERB_FORMATS VST3)
endif()

juce_add_plugin(BloomVerb
    COMPANY_NAME            "Blush Audio"
    BUNDLE_ID               com.blushaudio.bloomverb
    PLUGIN_MANUFACTURER_CODE Blsh
    PLUGIN_CODE             Blm2
    FORMATS                 ${BLOOMVERB_FORMATS}
    PRODUCT_NAME            "Bloom Verb"
    IS_SYNTH                FALSE
    NEEDS_MIDI_INPUT        FALSE
    NEEDS_MIDI_OUTPUT       FALSE
    IS_MIDI_EFFECT          FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD ${BLOOMVERB_COPY_PLUGIN}
    AU_MAIN_TYPE            kAudioUnitType_Effect
    VST3_CATEGORIES         Fx Reverb
)

target_sources(BloomVerb PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
)

# Panel artwork (the Blush wordmark).
juce_add_binary_data(BloomVerbAssets
    NAMESPACE BloomVerbAssets
    SOURCES Assets/wordmark.png
)

target_include_directories(BloomVerb PRIVATE Source)

target_compile_definitions(BloomVerb PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    # Audio codecs and WebP aren't used. Leaving them out keeps their code, and their licence
    # notices, out of the plugin. If any are turned back on, regenerate THIRD-PARTY-NOTICES.md
    # with Tools/Licensing/make_third_party_notices.py.
    JUCE_USE_FLAC=0
    JUCE_USE_OGGVORBIS=0
    JUCE_USE_OPUS=0
    JUCE_USE_MP3AUDIOFORMAT=0
    JUCE_USE_WEBP=0
)

target_link_libraries(BloomVerb
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
        BloomVerbAssets
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)

# Headless DSP tests (no JUCE): programs, bit-exactness, resamplers, analogue models, transitions
add_executable(BloomVerbCoreTests Tests/CoreTests.cpp)
target_include_directories(BloomVerbCoreTests PRIVATE Source)

enable_testing()
add_test(NAME BloomVerbCoreTests COMMAND BloomVerbCoreTests)

# A console app that compiles the plugin's processor and editor directly (the plugin target's
# shared code can't be linked into an app). Used by the saved-session tests and the snapshot tool.
function(bloomverb_console_app name main)
    juce_add_console_app(${name} PRODUCT_NAME "${name}")
    target_sources(${name} PRIVATE
        ${main}
        Source/PluginProcessor.cpp
        Source/PluginEditor.cpp
    )
    target_include_directories(${name} PRIVATE Source)
    target_compile_definitions(${name} PRIVATE
        JucePlugin_Name="Bloom Verb"
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_USE_FLAC=0
        JUCE_USE_OGGVORBIS=0
        JUCE_USE_OPUS=0
        JUCE_USE_MP3AUDIOFORMAT=0
        JUCE_USE_WEBP=0
    )
    target_link_libraries(${name} PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
        BloomVerbAssets
        juce::juce_recommended_config_flags
    )
endfunction()

# Saved-session tests: sessions from older versions still load (TODO 10)
bloomverb_console_app(BloomVerbStateTests Tests/StateTests.cpp)
add_test(NAME BloomVerbStateTests COMMAND BloomVerbStateTests)

# Developer tool: render the editor to a PNG without a host (for reviewing GUI changes).
#   cmake -DBLOOMVERB_SNAPSHOT=ON ...; Build/BloomVerbSnapshot_artefacts/<cfg>/BloomVerbSnapshot out.png [program] [engine]
option(BLOOMVERB_SNAPSHOT "Build the editor snapshot tool" OFF)
if(BLOOMVERB_SNAPSHOT)
    bloomverb_console_app(BloomVerbSnapshot Tools/Snapshot/Main.cpp)
endif()
