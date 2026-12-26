cmake_minimum_required(VERSION 3.22)
project(Expander VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Disable optional JUCE features that need webkit2gtk / libcurl (not always
# available on headless Linux / newer Ubuntu). Global so JUCE's own modules
# pick them up too.
add_compile_definitions(JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)

if (MSVC)
    add_compile_options(/FI"${CMAKE_CURRENT_SOURCE_DIR}/src/core/MsvcCompat.h")
endif()


if(APPLE)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "10.15" CACHE STRING "Minimum OS X deployment version")
endif()

# ---- Vendored pure-C++ DSP (self-contained; override to use local checkouts) ----
set(EXPANDER_SIMPLE303_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/Simple303_DSPCode"
    CACHE PATH "Open303/rosic DSP (vendored)")

# ---- JUCE (reuse a local checkout if present, else fetch) -------------------
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../Simple303/_deps/juce-src/CMakeLists.txt")
    set(FETCHCONTENT_SOURCE_DIR_JUCE "${CMAKE_CURRENT_SOURCE_DIR}/../Simple303/_deps/juce-src"
        CACHE PATH "Local JUCE source" FORCE)
endif()

include(FetchContent)
FetchContent_Declare(
    JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG        8.0.18-security
)
FetchContent_MakeAvailable(JUCE)

# ---- Pure C++ core (no JUCE, no libjack) -----------------------------------
file(GLOB ROSIC_SOURCES "${EXPANDER_SIMPLE303_DIR}/*.cpp")

add_library(expander_core STATIC
    src/core/Arpeggiator.cpp
    src/core/PatternSequencer.cpp
    src/core/ModLfo.cpp
    src/core/Channel.cpp
    src/core/ModuleRegistry.cpp
    src/core/ModulePlugin.cpp
    src/core/ParameterMap.cpp
    src/core/Session.cpp
    src/fx/Compressor.cpp
    src/fx/Delay.cpp
    src/fx/TrackInsert.cpp
    src/fx/StereoWidener.cpp
    src/fx/Eq.cpp
    src/fx/Reverb.cpp
    src/modules/RegisterModules.cpp
    src/modules/tb303/Tb303Module.cpp
    src/modules/vapoly/VaPolyModule.cpp
    src/modules/fm/FmModule.cpp
    src/modules/pd/PdModule.cpp
    src/modules/granular/GranularModule.cpp
    src/modules/thump/ThumpModule.cpp
    src/modules/mnm/MnmMachines.cpp
    src/modules/mnm/MnmVoiceRunner.cpp
    src/modules/monobox/MonoBoxModule.cpp
    src/modules/rings/RingsModule.cpp
    src/modules/plaits/PlaitsModule.cpp
    src/modules/strata/StrataModule.cpp
    src/modules/stratim/StratimModule.cpp
    src/modules/strata/WavetableBank.cpp
    third_party/mutable_plaits/plaits/resources.cc
    third_party/mutable_plaits/plaits/dsp/voice.cc
    third_party/mutable_plaits/plaits/dsp/chords/chord_bank.cc
    third_party/mutable_plaits/plaits/dsp/engine/additive_engine.cc
    third_party/mutable_plaits/plaits/dsp/engine/bass_drum_engine.cc
    third_party/mutable_plaits/plaits/dsp/engine/chord_engine.cc
    third_party/mutable_plaits/plaits/dsp/engine/fm_engine.cc
    third_party/mutable_plaits/plaits/dsp/engine/grain_engine.cc
    third_party/mutable_plaits/plaits/dsp/engine/hi_hat_engine.cc
    third_party/mutable_plaits/plaits/dsp/engine/modal_engine.cc
    third_party/mutable_plaits/plaits/dsp/engine/noise_engine.cc
    third_party/mutable_plaits/plaits/dsp/engine/particle_engine.cc
    third_party/mutable_plaits/plaits/dsp/engine/snare_drum_engine.cc
    third_party/mutable_plaits/plaits/dsp/engine/speech_engine.cc
    third_party/mutable_plaits/plaits/dsp/engine/string_engine.cc
    third_party/mutable_plaits/plaits/dsp/engine/swarm_engine.cc
    third_party/mutable_plaits/plaits/dsp/engine/virtual_analog_engine.cc
    third_party/mutable_plaits/plaits/dsp/engine/waveshaping_engine.cc
    third_party/mutable_plaits/plaits/dsp/engine/wavetable_engine.cc
    third_party/mutable_plaits/plaits/dsp/engine2/chiptune_engine.cc
    third_party/mutable_plaits/plaits/dsp/engine2/phase_distortion_engine.cc
    third_party/mutable_plaits/plaits/dsp/engine2/six_op_engine.cc
    third_party/mutable_plaits/plaits/dsp/engine2/string_machine_engine.cc
    third_party/mutable_plaits/plaits/dsp/engine2/virtual_analog_vcf_engine.cc
    third_party/mutable_plaits/plaits/dsp/engine2/wave_terrain_engine.cc
    third_party/mutable_plaits/plaits/dsp/fm/algorithms.cc
    third_party/mutable_plaits/plaits/dsp/fm/dx_units.cc
    third_party/mutable_plaits/plaits/dsp/physical_modelling/modal_voice.cc
    third_party/mutable_plaits/plaits/dsp/physical_modelling/resonator.cc
    third_party/mutable_plaits/plaits/dsp/physical_modelling/string.cc
    third_party/mutable_plaits/plaits/dsp/physical_modelling/string_voice.cc
    third_party/mutable_plaits/plaits/dsp/speech/lpc_speech_synth.cc
    third_party/mutable_plaits/plaits/dsp/speech/lpc_speech_synth_controller.cc
    third_party/mutable_plaits/plaits/dsp/speech/lpc_speech_synth_phonemes.cc
    third_party/mutable_plaits/plaits/dsp/speech/lpc_speech_synth_words.cc
    third_party/mutable_plaits/plaits/dsp/speech/naive_speech_synth.cc
    third_party/mutable_plaits/plaits/dsp/speech/sam_speech_synth.cc
    third_party/mutable_rings/rings/dsp/part.cc
    third_party/mutable_rings/rings/dsp/resonator.cc
    third_party/mutable_rings/rings/dsp/string.cc
    third_party/mutable_rings/rings/dsp/string_synth_part.cc
    third_party/mutable_rings/rings/dsp/fm_voice.cc
    third_party/mutable_rings/rings/resources.cc
    third_party/mutable_rings/stmlib/dsp/atan.cc
    third_party/mutable_rings/stmlib/dsp/units.cc
    third_party/mutable_rings/stmlib/utils/random.cc
    src/modules/alloy/AlloyModule.cpp
    src/modules/md/MdMachines.cpp
    src/modules/md/MdVoiceRunner.cpp
    src/modules/complex/ComplexModule.cpp
    src/modules/superwave/SuperWaveModule.cpp
    src/modules/flute/FluteModule.cpp
    src/modules/sublab/SublabModule.cpp
    src/app/AudioEngine.cpp
    ${ROSIC_SOURCES}
)

target_include_directories(expander_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src/core
    ${CMAKE_CURRENT_SOURCE_DIR}/src/fx
    ${CMAKE_CURRENT_SOURCE_DIR}/src/modules
    ${CMAKE_CURRENT_SOURCE_DIR}/src/modules/md
    ${CMAKE_CURRENT_SOURCE_DIR}/src/modules/mnm
    ${CMAKE_CURRENT_SOURCE_DIR}/src/modules/monobox
    ${CMAKE_CURRENT_SOURCE_DIR}/src/modules/rings
    ${CMAKE_CURRENT_SOURCE_DIR}/src/modules/plaits
    ${CMAKE_CURRENT_SOURCE_DIR}/src/modules/strata
    ${CMAKE_CURRENT_SOURCE_DIR}/src/modules/flute
    ${CMAKE_CURRENT_SOURCE_DIR}/src/modules/complex
    ${CMAKE_CURRENT_SOURCE_DIR}/src/modules/sublab
    ${CMAKE_CURRENT_SOURCE_DIR}/src/app
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/opxy_mnmd/opxy_shim
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/opxy_mnmd/lib
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/opxy_mnmd/voices
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/mutable_rings
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/mutable_plaits
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/mutable_rings/stmlib
    ${EXPANDER_SIMPLE303_DIR}
)
target_include_directories(expander_core PRIVATE
    ${EXPANDER_SIMPLE303_DIR}
)

target_compile_definitions(expander_core PUBLIC _USE_MATH_DEFINES NOMINMAX)

if(UNIX AND NOT APPLE)
    target_link_libraries(expander_core PUBLIC dl)
endif()

# ---- Standalone JUCE app ---------------------------------------------------
juce_add_gui_app(Expander
    PRODUCT_NAME "Digispander"
    COMPANY_NAME "Atlin"
    VERSION ${PROJECT_VERSION}
)

target_sources(Expander PRIVATE
    src/app/main.cpp
    src/app/ExpanderApp.cpp
    src/app/JuceAudioIO.cpp
    src/app/MidiInputRouter.cpp
    src/app/SessionJson.cpp
    src/app/PresetStore.cpp
    src/app/SessionSync.cpp
    src/app/ProjectStore.cpp
    src/app/PerformanceSet.cpp
    src/app/SessionRecorder.cpp
    src/ui/ExpanderEditor.cpp
    src/ui/ExpanderEditorDraw.cpp
    src/ui/ExpanderEditorModals.cpp
    src/ui/ExpanderEditorPerf.cpp
    src/ui/ExpanderEditorSeq.cpp
    src/ui/ExpanderEditorInput.cpp
    src/ui/PixelVisualizer.cpp
    src/ui/viz/RegisterViz.cpp
    src/ui/viz/VizRegistry.cpp
    src/ui/viz/GolViz.cpp
    src/ui/viz/DustViz.cpp
    src/ui/viz/ScanViz.cpp
    src/ui/viz/CymaViz.cpp
    src/ui/viz/RainViz.cpp
    src/ui/viz/OffViz.cpp
    src/ui/viz/TopoViz.cpp
    src/ui/viz/TuringViz.cpp
    src/ui/viz/MetaViz.cpp
    src/ui/viz/XorViz.cpp
    src/ui/viz/HyperViz.cpp
    src/ui/viz/VoronoiViz.cpp
)
if(UNIX AND NOT APPLE)
    target_sources(Expander PRIVATE src/app/JackAudioIO.cpp)
endif()

target_include_directories(Expander PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src/app
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ui
    ${CMAKE_CURRENT_SOURCE_DIR}/src/fx
)

target_link_libraries(Expander PRIVATE
    expander_core
    juce::juce_gui_basics
    juce::juce_gui_extra
    juce::juce_audio_devices
    juce::juce_data_structures
)
if(UNIX AND NOT APPLE)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(JACK REQUIRED IMPORTED_TARGET jack)
    target_link_libraries(Expander PRIVATE PkgConfig::JACK)
endif()

target_compile_definitions(Expander PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    _USE_MATH_DEFINES
    NOMINMAX
)

# ---- Probe CLI (Linux/JACK only) -------------------------------------------
if(UNIX AND NOT APPLE)
juce_add_console_app(expander_probe
    PRODUCT_NAME "expander-probe"
    VERSION ${PROJECT_VERSION}
)

target_sources(expander_probe PRIVATE
    src/app/probe_main.cpp
    src/app/JackAudioIO.cpp
    src/app/MidiInputRouter.cpp
)

target_include_directories(expander_probe PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src/app
)

target_link_libraries(expander_probe PRIVATE
    expander_core
    juce::juce_audio_devices
    PkgConfig::JACK
)
endif()

# ---- Tests -----------------------------------------------------------------
enable_testing()

add_executable(expander_tests
    tests/test_main.cpp
    tests/test_cc_map.cpp
    tests/test_dsp.cpp
    tests/test_loopback.cpp
    tests/test_arp.cpp
    tests/test_ringbuffer.cpp
    tests/test_viz_taps.cpp
    tests/test_visualizer.cpp
    tests/test_session_defaults.cpp
    tests/test_cc_isolation.cpp
    tests/test_lfo.cpp
    tests/test_clock_panic.cpp
    tests/test_batch2.cpp
    tests/test_batch3.cpp
    tests/test_lfo_guard.cpp
    tests/test_calibration.cpp
    tests/test_md_dsp.cpp
    tests/test_fx_types.cpp
    tests/test_flute.cpp
    tests/test_complex.cpp
    tests/test_insert_fx.cpp
    tests/test_sublab.cpp
    tests/test_superwave.cpp
    tests/test_strata.cpp
    src/ui/PixelVisualizer.cpp
    src/ui/viz/RegisterViz.cpp
    src/ui/viz/VizRegistry.cpp
    src/ui/viz/GolViz.cpp
    src/ui/viz/DustViz.cpp
    src/ui/viz/ScanViz.cpp
    src/ui/viz/CymaViz.cpp
    src/ui/viz/RainViz.cpp
    src/ui/viz/OffViz.cpp
    src/ui/viz/TopoViz.cpp
    src/ui/viz/TuringViz.cpp
    src/ui/viz/MetaViz.cpp
    src/ui/viz/XorViz.cpp
    src/ui/viz/HyperViz.cpp
    src/ui/viz/VoronoiViz.cpp
)

target_include_directories(expander_tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/tests
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ui
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/viz
    ${EXPANDER_SIMPLE303_DIR}
)

target_link_libraries(expander_tests PRIVATE expander_core)

add_test(NAME expander_tests COMMAND expander_tests)

# ---- JUCE -> Engine integration test ---------------------------------------
juce_add_console_app(expander_juce_test
    PRODUCT_NAME "expander-juce-test"
    VERSION ${PROJECT_VERSION}
)

target_sources(expander_juce_test PRIVATE
    tests/juce_engine_test.cpp
    src/app/MidiInputRouter.cpp
    src/app/PresetStore.cpp
    src/app/SessionSync.cpp
    src/app/ProjectStore.cpp
    src/app/PerformanceSet.cpp
    src/app/SessionJson.cpp
    src/app/SessionRecorder.cpp
    src/ui/ExpanderEditor.cpp
    src/ui/ExpanderEditorDraw.cpp
    src/ui/ExpanderEditorModals.cpp
    src/ui/ExpanderEditorPerf.cpp
    src/ui/ExpanderEditorSeq.cpp
    src/ui/ExpanderEditorInput.cpp
    src/ui/PixelVisualizer.cpp
    src/ui/viz/RegisterViz.cpp
    src/ui/viz/VizRegistry.cpp
    src/ui/viz/GolViz.cpp
    src/ui/viz/DustViz.cpp
    src/ui/viz/ScanViz.cpp
    src/ui/viz/CymaViz.cpp
    src/ui/viz/RainViz.cpp
    src/ui/viz/OffViz.cpp
    src/ui/viz/TopoViz.cpp
    src/ui/viz/TuringViz.cpp
    src/ui/viz/MetaViz.cpp
    src/ui/viz/XorViz.cpp
    src/ui/viz/HyperViz.cpp
    src/ui/viz/VoronoiViz.cpp
)

target_include_directories(expander_juce_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src/app
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ui
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/viz
)

target_link_libraries(expander_juce_test PRIVATE
    expander_core
    juce::juce_audio_basics
    juce::juce_audio_devices
    juce::juce_gui_basics
    juce::juce_gui_extra
    juce::juce_graphics
    juce::juce_core
    juce::juce_data_structures
)

# JACK backend headroom test (Linux): exercises JackAudioIO::start() sizing.
if(UNIX AND NOT APPLE)
    target_sources(expander_juce_test PRIVATE src/app/JackAudioIO.cpp)
    target_link_libraries(expander_juce_test PRIVATE PkgConfig::JACK)
endif()

add_test(NAME expander_juce_test COMMAND expander_juce_test)

# ---- Windows stack reserve -------------------------------------------------
# MSVC gives each disjoint scoped local in the large juce_engine_test main()
# its own stack slot (11 AudioEngine objects at ~64KB apiece, plus Session
# and ExpanderEditor locals), so that frame approaches/exceeds the default
# 1MB stack reserve and faults before producing output on windows-latest
# (expander_juce_test SEGFAULT, while Linux/macOS pass with 8MB mains).
# Reserve 8MB for the MSVC executables, matching Linux/macOS.
if(MSVC)
    foreach(_tgt Expander expander_tests expander_juce_test)
        target_link_options(${_tgt} PRIVATE /STACK:33554432)
    endforeach()
endif()