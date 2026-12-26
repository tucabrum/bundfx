cmake_minimum_required(VERSION 3.22)

project(BundFx VERSION 0.16.3 LANGUAGES C CXX)

# Aviso de atualizacao: "dono/repositorio" do GitHub onde as releases sao publicadas.
# Vazio = o app nao consulta nada (o menu de versao diz que nao esta configurado).
set(BUNDFX_UPDATE_REPO "" CACHE STRING "GitHub owner/repo checked for new releases")

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Runtime estatico: gera um .exe unico, que roda em outro PC sem instalar o VC++ Redistributable.
if (NOT DEFINED CMAKE_MSVC_RUNTIME_LIBRARY)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

# Dependencias fora do repositorio (veja o README): por padrao em %USERPROFILE%\dev\sdk
set(BUNDFX_SDK_DIR "$ENV{USERPROFILE}/dev/sdk" CACHE PATH "Pasta com JUCE, ASIO SDK, NAM e Eigen")
set(JUCE_DIR "${BUNDFX_SDK_DIR}/JUCE" CACHE PATH "Pasta do JUCE")
set(ASIO_SDK_DIR "${BUNDFX_SDK_DIR}/asiosdk" CACHE PATH "Pasta do ASIO SDK da Steinberg")

add_subdirectory(${JUCE_DIR} ${CMAKE_BINARY_DIR}/juce EXCLUDE_FROM_ALL)

# ---------------------------------------------------------------------------
# bundfx_nam: capturas NAM (Neural Amp Modeler, MIT) + Eigen. O NAM pede C++20, entao fica numa
# biblioteca propria; o resto do app conversa com ela so pela interface de Source/DSP/NamEngine.h.
set(NAM_DIR "${BUNDFX_SDK_DIR}/NeuralAmpModelerCore-0.6.2" CACHE PATH "Pasta do NeuralAmpModelerCore")
set(EIGEN_DIR "${BUNDFX_SDK_DIR}/eigen-3.4.0" CACHE PATH "Pasta do Eigen")
file(GLOB NAM_SOURCES ${NAM_DIR}/NAM/*.cpp ${NAM_DIR}/NAM/wavenet/*.cpp)
add_library(bundfx_nam OBJECT ${NAM_SOURCES} Source/DSP/NamEngine.cpp)
set_target_properties(bundfx_nam PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
target_include_directories(bundfx_nam PRIVATE ${NAM_DIR} ${NAM_DIR}/Dependencies/nlohmann)
target_include_directories(bundfx_nam SYSTEM PRIVATE ${EIGEN_DIR})
target_compile_definitions(bundfx_nam PRIVATE NAM_SAMPLE_FLOAT NAM_ENABLE_A2_FAST NOMINMAX WIN32_LEAN_AND_MEAN _USE_MATH_DEFINES)
if (MSVC)
    target_compile_options(bundfx_nam PRIVATE /MP /bigobj /O2 /fp:fast /W0)
endif()

juce_add_gui_app(BundFx
    PRODUCT_NAME "BundFx"
    COMPANY_NAME "BundFx"
    ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/Resources/icon.png"
    VERSION 0.16.3)

target_sources(BundFx PRIVATE
    Source/Main.cpp
    Source/Engine/GuitarProcessor.cpp
    Source/Engine/RecordingExport.cpp
    Source/UI/MainComponent.cpp)

target_include_directories(BundFx PRIVATE
    Source
    ${ASIO_SDK_DIR}/common)

target_compile_definitions(BundFx PRIVATE
    BUNDFX_VERSION="${PROJECT_VERSION}"
    JUCE_ASIO=1
    JUCE_WASAPI=1
    JUCE_DIRECTSOUND=0
    JUCE_USE_MP3AUDIOFORMAT=1
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_APPLICATION_NAME_STRING="$<TARGET_PROPERTY:BundFx,JUCE_PRODUCT_NAME>"
    JUCE_APPLICATION_VERSION_STRING="$<TARGET_PROPERTY:BundFx,JUCE_VERSION>"
    BUNDFX_UPDATE_REPO="${BUNDFX_UPDATE_REPO}")

target_link_libraries(BundFx PRIVATE
    bundfx_nam
    juce::juce_audio_utils
    juce::juce_dsp
    juce::juce_recommended_config_flags
    juce::juce_recommended_lto_flags
    juce::juce_recommended_warning_flags)

if (MSVC)
    target_compile_options(BundFx PRIVATE /MP /bigobj)
endif()

# ---------------------------------------------------------------------------
# BundFxPlugin: o mesmo BundFx como plugin VST3 (Reaper, Cubase, Studio One, Ableton...)
juce_add_plugin(BundFxPlugin
    PRODUCT_NAME "BundFx"
    PLUGIN_NAME "BundFx"
    COMPANY_NAME "BundFx"
    PLUGIN_MANUFACTURER_CODE Bund
    PLUGIN_CODE BnFx
    FORMATS VST3
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD FALSE
    VST3_CATEGORIES Fx Distortion
    ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/Resources/icon.png"
    VERSION 0.16.3)

target_sources(BundFxPlugin PRIVATE
    Source/Plugin/PluginEntry.cpp
    Source/Engine/GuitarProcessor.cpp
    Source/Engine/RecordingExport.cpp
    Source/UI/MainComponent.cpp)

target_include_directories(BundFxPlugin PRIVATE Source)

target_compile_definitions(BundFxPlugin PUBLIC
    BUNDFX_VERSION="${PROJECT_VERSION}"
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_USE_MP3AUDIOFORMAT=1)

target_link_libraries(BundFxPlugin PRIVATE
    bundfx_nam
    juce::juce_audio_utils
    juce::juce_dsp
    juce::juce_recommended_config_flags
    juce::juce_recommended_lto_flags
    juce::juce_recommended_warning_flags)

if (MSVC)
    target_compile_options(BundFxPlugin PRIVATE /MP /bigobj)
endif()

# ---------------------------------------------------------------------------
# BundFxRender: renderiza os presets offline com uma guitarra sintetizada (ou um DI seu)
juce_add_console_app(BundFxRender PRODUCT_NAME "BundFxRender")

target_sources(BundFxRender PRIVATE
    Tools/RenderDemos.cpp
    Source/Engine/GuitarProcessor.cpp
    Source/Engine/RecordingExport.cpp
    Source/UI/MainComponent.cpp)

target_include_directories(BundFxRender PRIVATE Source)

target_compile_definitions(BundFxRender PRIVATE
    BUNDFX_VERSION="${PROJECT_VERSION}"
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_USE_MP3AUDIOFORMAT=1
    JUCE_PLUGINHOST_VST3=1
    BUNDFX_UPDATE_REPO="${BUNDFX_UPDATE_REPO}")

target_link_libraries(BundFxRender PRIVATE
    bundfx_nam
    juce::juce_audio_utils
    juce::juce_dsp
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

if (MSVC)
    # simbolos de depuracao tambem no Release do renderizador (para diagnosticar falhas)
    target_compile_options(BundFxRender PRIVATE $<$<CONFIG:Release>:/Zi>)
    target_link_options(BundFxRender PRIVATE $<$<CONFIG:Release>:/DEBUG>)
endif()
