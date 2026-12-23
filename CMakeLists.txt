cmake_minimum_required(VERSION 3.25.0)

project(yarrr_gnome
    VERSION 1.0.0
    DESCRIPTION "Yarrr Gnome - dual waveform morphing VST3 synthesizer"
    LANGUAGES C CXX
)

set(SMTG_ENABLE_VST3_PLUGIN_EXAMPLES OFF CACHE BOOL "" FORCE)
set(SMTG_ENABLE_VST3_HOSTING_EXAMPLES ON CACHE BOOL "" FORCE)
set(SMTG_ENABLE_VSTGUI_SUPPORT ON CACHE BOOL "" FORCE)
set(SMTG_CREATE_PLUGIN_LINK OFF CACHE BOOL "" FORCE)
set(SMTG_CREATE_MODULE_INFO ON CACHE BOOL "" FORCE)
set(SMTG_RUN_VST_VALIDATOR OFF CACHE BOOL "" FORCE)

add_subdirectory(external/vst3sdk)

set(core_sources
    source/parameters.h
    source/wavetables.h
    source/wavetables.cpp
    source/synth.h
    source/synth.cpp
)

set(plugin_sources
    ${core_sources}
    source/pluginids.h
    source/state.h
    source/processor.h
    source/processor.cpp
    source/controller.h
    source/controller.cpp
    source/editor.h
    source/editor.cpp
    source/entry.cpp
    external/vst3sdk/public.sdk/source/main/moduleinit.cpp
)

if(SMTG_WIN)
    list(APPEND plugin_sources external/vst3sdk/public.sdk/source/main/dllmain.cpp)
elseif(SMTG_MAC)
    list(APPEND plugin_sources external/vst3sdk/public.sdk/source/main/macmain.cpp)
elseif(SMTG_LINUX)
    list(APPEND plugin_sources external/vst3sdk/public.sdk/source/main/linuxmain.cpp)
endif()

smtg_add_vst3plugin(yarrr_gnome PACKAGE_NAME "YarrrGnome" SOURCES_LIST ${plugin_sources})
smtg_target_configure_version_file(yarrr_gnome)

target_compile_features(yarrr_gnome PRIVATE cxx_std_17)
target_include_directories(yarrr_gnome PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/source")
target_link_libraries(yarrr_gnome PRIVATE sdk vstgui_support)

if(SMTG_WIN)
    target_compile_definitions(yarrr_gnome PRIVATE NOMINMAX _USE_MATH_DEFINES)
endif()

# Standalone DSP verification executable (no VST3 SDK dependency)
add_executable(yarrr_gnome_tests tests/engine_tests.cpp ${core_sources})
target_compile_features(yarrr_gnome_tests PRIVATE cxx_std_17)
target_include_directories(yarrr_gnome_tests PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/source"
    "${CMAKE_CURRENT_SOURCE_DIR}/external/vst3sdk")
