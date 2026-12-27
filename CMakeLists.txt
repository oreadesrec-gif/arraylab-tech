cmake_minimum_required(VERSION 3.22)
project(ArrayLab VERSION 1.7.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.9
    GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(JUCE)

# Engine: plain C++, no JUCE, so it can be unit-tested on its own.
add_library(arraylab_engine STATIC
    src/Fft.cpp
    src/DelayEstimator.cpp
    src/Onset.cpp
    src/PhaseFir.cpp)
target_include_directories(arraylab_engine PUBLIC src)
set_target_properties(arraylab_engine PROPERTIES POSITION_INDEPENDENT_CODE ON)

juce_add_plugin(ArrayLab
    COMPANY_NAME "ArrayLab"
    PRODUCT_NAME "ArrayLab"
    PLUGIN_MANUFACTURER_CODE Arlb
    PLUGIN_CODE Alp1
    FORMATS VST3
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    VST3_CATEGORIES Fx Tools Analyzer
    COPY_PLUGIN_AFTER_BUILD FALSE)

target_sources(ArrayLab PRIVATE
    src/Hub.cpp
    src/PluginProcessor.cpp
    src/PluginEditor.cpp
    src/StageView.cpp
    src/Inspector.cpp
    src/CheckView.cpp
    src/DetailView.cpp
    src/StripView.cpp
    src/ListenView.cpp)

target_compile_definitions(ArrayLab PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(ArrayLab
    PRIVATE
        arraylab_engine
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)

enable_testing()
add_executable(engine_test tests/engine_test.cpp)
target_include_directories(engine_test PRIVATE tests)
target_link_libraries(engine_test PRIVATE arraylab_engine)
add_test(NAME engine_test COMMAND engine_test)

juce_add_console_app(link_test PRODUCT_NAME "link_test")
target_sources(link_test PRIVATE tests/link_test.cpp)
target_link_libraries(link_test PRIVATE ArrayLab juce::juce_audio_utils juce::juce_dsp)
add_test(NAME link_test COMMAND link_test)

juce_add_console_app(joint_test PRODUCT_NAME "joint_test")
target_sources(joint_test PRIVATE tests/joint_test.cpp)
target_link_libraries(joint_test PRIVATE ArrayLab juce::juce_audio_utils juce::juce_dsp)
add_test(NAME joint_test COMMAND joint_test)

juce_add_console_app(piano_test PRODUCT_NAME "piano_test")
target_sources(piano_test PRIVATE tests/piano_test.cpp)
target_link_libraries(piano_test PRIVATE ArrayLab juce::juce_audio_utils juce::juce_dsp)
add_test(NAME piano_test COMMAND piano_test)

juce_add_console_app(mix_test PRODUCT_NAME "mix_test")
target_sources(mix_test PRIVATE tests/mix_test.cpp)
target_link_libraries(mix_test PRIVATE ArrayLab juce::juce_audio_utils juce::juce_dsp)
add_test(NAME mix_test COMMAND mix_test)

# Not a test: runs a real multitrack recording through the plugins and says what the engine does with it.
juce_add_console_app(take_tool PRODUCT_NAME "take_tool")
target_sources(take_tool PRIVATE tests/take_tool.cpp)
target_link_libraries(take_tool PRIVATE ArrayLab juce::juce_audio_utils juce::juce_dsp)

# Not a test: draws every view of the window on a made-up session, to look at the interface without a host.
juce_add_gui_app(ui_shots PRODUCT_NAME "ui_shots")
target_sources(ui_shots PRIVATE tests/ui_shots.cpp)
target_compile_definitions(ui_shots PRIVATE JUCE_MODAL_LOOPS_PERMITTED=1)
target_link_libraries(ui_shots PRIVATE ArrayLab juce::juce_audio_utils juce::juce_dsp)

# The two tools are built when asked for by name, not with everything else.
set_target_properties(take_tool ui_shots PROPERTIES EXCLUDE_FROM_ALL TRUE)
