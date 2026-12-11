cmake_minimum_required(VERSION 3.22)
project(OkeFit VERSION 1.1.0)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

option(DEMO_BUILD "30-day trial build" OFF)
if(DEMO_BUILD)
    set(PNAME "Oke Fit Demo")
    set(PCODE Okfd)
    set(DEMO_DEF 1)
else()
    set(PNAME "Oke Fit")
    set(PCODE Okft)
    set(DEMO_DEF 0)
endif()

include(FetchContent)
FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 8.0.12 GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(JUCE)

juce_add_plugin(OkeFit
    PRODUCT_NAME "${PNAME}"
    COMPANY_NAME "DAIV Soundworks"
    PLUGIN_MANUFACTURER_CODE Daiv
    PLUGIN_CODE ${PCODE}
    FORMATS VST3 Standalone
    VST3_CATEGORIES Fx EQ
    NEEDS_WEBVIEW2 TRUE
    MICROPHONE_PERMISSION_ENABLED TRUE)

juce_add_binary_data(OkeFitUI SOURCES ui/index.html)
target_sources(OkeFit PRIVATE Source/Plugin.cpp)
target_compile_definitions(OkeFit PUBLIC
    DAIV_DEMO=${DEMO_DEF} JUCE_WEB_BROWSER=1 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_USE_WIN_WEBVIEW2_WITH_STATIC_LINKING=1)
target_link_libraries(OkeFit
    PRIVATE OkeFitUI juce::juce_audio_utils juce::juce_gui_extra
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags)
