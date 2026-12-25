if(NOT APPLE)
    message(FATAL_ERROR "The desktop simulator currently targets macOS.")
endif()

enable_language(C)
enable_language(OBJCXX)
find_package(SDL2 CONFIG REQUIRED)

include(FetchContent)
if(POLICY CMP0135)
    cmake_policy(SET CMP0135 NEW)
endif()
set(LV_BUILD_CONF_PATH "${CMAKE_CURRENT_SOURCE_DIR}/lv_conf.h" CACHE FILEPATH "")
set(LV_BUILD_SET_CONFIG_OPTS OFF CACHE BOOL "")
set(CONFIG_LV_BUILD_DEMOS OFF CACHE BOOL "")
set(CONFIG_LV_BUILD_EXAMPLES OFF CACHE BOOL "")
set(CONFIG_LV_USE_THORVG OFF CACHE BOOL "")
FetchContent_Declare(lvgl
    URL https://codeload.github.com/lvgl/lvgl/tar.gz/a57f5f6880774798fed780267f0c7f7ed28e4973
    URL_HASH SHA256=60fae160c1b4495e49631d4bfee25f9b76eaf36c1e0a6f377ff838dda75b792e
)
FetchContent_MakeAvailable(lvgl)

# Keep inference local and ship the model in the macOS bundle.
set(BUILD_SHARED_LIBS OFF CACHE BOOL "")
set(WHISPER_BUILD_TESTS OFF CACHE BOOL "")
set(WHISPER_BUILD_EXAMPLES OFF CACHE BOOL "")
set(WHISPER_BUILD_SERVER OFF CACHE BOOL "")
set(GGML_METAL OFF CACHE BOOL "")
set(GGML_OPENMP OFF CACHE BOOL "")
set(GGML_NATIVE OFF CACHE BOOL "")
FetchContent_Declare(whisper
    URL https://codeload.github.com/ggml-org/whisper.cpp/tar.gz/48f628a84833905ee4a0658ee6d4a5c915ce1997
    URL_HASH SHA256=17c4189d2ba98fedac681dc76944476217008f2c7268784bd519bf069ca37e3a
)
FetchContent_MakeAvailable(whisper)

set(VAT_MODEL_NAME ggml-base-q5_1.bin)
set(VAT_SPEECH_MODEL "${CMAKE_BINARY_DIR}/models/${VAT_MODEL_NAME}" CACHE FILEPATH
    "Whisper base Q5_1 model")
set(VAT_MODEL_HASH 422f1ae452ade6f30a004d7e5c6a43195e4433bc370bf23fac9cc591f01a8898)
if(NOT EXISTS "${VAT_SPEECH_MODEL}")
    set(temp_model "${VAT_SPEECH_MODEL}.download")
    file(DOWNLOAD
        https://huggingface.co/ggerganov/whisper.cpp/resolve/main/${VAT_MODEL_NAME}
        "${temp_model}"
        EXPECTED_HASH SHA256=${VAT_MODEL_HASH}
        INACTIVITY_TIMEOUT 30
        SHOW_PROGRESS
    )
    file(RENAME "${temp_model}" "${VAT_SPEECH_MODEL}")
endif()
file(SHA256 "${VAT_SPEECH_MODEL}" model_hash)
if(NOT model_hash STREQUAL VAT_MODEL_HASH)
    message(FATAL_ERROR "The local Whisper model did not match the expected checksum.")
endif()
set_source_files_properties("${VAT_SPEECH_MODEL}" PROPERTIES MACOSX_PACKAGE_LOCATION Resources)

# Noto Sans SC renders the on-screen diagnostics text (OFL, see font/NotoSansSC-OFL.txt).
set(VAT_FONT_NAME NotoSansSC.ttf)
set(VAT_FONT "${CMAKE_BINARY_DIR}/models/${VAT_FONT_NAME}" CACHE FILEPATH
    "Noto Sans SC variable font for the diagnostics panel")
set(VAT_FONT_HASH a3041811a78c361b1de50f953c805e0244951c21c5bd412f7232ef0d899af0da)
if(NOT EXISTS "${VAT_FONT}")
    file(DOWNLOAD
        "https://github.com/google/fonts/raw/main/ofl/notosanssc/NotoSansSC%5Bwght%5D.ttf"
        "${VAT_FONT}.download"
        EXPECTED_HASH SHA256=${VAT_FONT_HASH}
        INACTIVITY_TIMEOUT 60
        SHOW_PROGRESS
    )
    file(RENAME "${VAT_FONT}.download" "${VAT_FONT}")
endif()
file(SHA256 "${VAT_FONT}" font_hash)
if(NOT font_hash STREQUAL VAT_FONT_HASH)
    message(FATAL_ERROR "The diagnostics font did not match the expected checksum.")
endif()
set_source_files_properties("${VAT_FONT}" PROPERTIES MACOSX_PACKAGE_LOCATION Resources)

include(cmake/Sherpa.cmake)

set(VAT_VOICE_ASSETS
    voice/water.wav voice/cold.wav voice/down.wav voice/quiet.wav voice/inside.wav
    voice/light.wav voice/murmur.wav
)
set_source_files_properties(${VAT_VOICE_ASSETS} PROPERTIES MACOSX_PACKAGE_LOCATION Resources/voice)
set(VAT_FONT_LICENSE "${CMAKE_CURRENT_SOURCE_DIR}/font/NotoSansSC-OFL.txt")
set_source_files_properties("${VAT_FONT_LICENSE}" PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
add_executable(vat_desktop MACOSX_BUNDLE main.mm save.mm audio.cpp dialogue.cpp recognition.cpp
    response.cpp tank.cpp panel.cpp diagnostics.cpp synth.cpp keywords.cpp voice.cpp
    "${VAT_SPEECH_MODEL}" "${VAT_FONT}" "${VAT_FONT_LICENSE}" ${VAT_VOICE_ASSETS}
    ${VAT_SHERPA_ASSETS} ${VAT_SHERPA_FRAMEWORKS})
target_link_libraries(vat_desktop PRIVATE vat_core lvgl::lvgl SDL2::SDL2-static whisper vat_sherpa
    "-framework AVFoundation" "-framework AppKit")
set_target_properties(vat_desktop PROPERTIES
    BUILD_WITH_INSTALL_RPATH YES
    INSTALL_RPATH "@executable_path/../Frameworks"
    OBJCXX_STANDARD 17
    OBJCXX_STANDARD_REQUIRED YES
    OUTPUT_NAME "Brain in Glass"
    MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/Info.plist"
)

include(cmake/Dialogue.cmake)

if(BUILD_TESTING)
    add_executable(vat_desktop_audio_tests ../tests/desktop_audio_test.cpp audio.cpp response.cpp)
    target_compile_features(vat_desktop_audio_tests PRIVATE cxx_std_17)
    target_include_directories(vat_desktop_audio_tests PRIVATE .)
    target_link_libraries(vat_desktop_audio_tests PRIVATE SDL2::SDL2)
    add_test(NAME vat_desktop_audio_tests COMMAND vat_desktop_audio_tests)

    add_executable(vat_desktop_speech_tests ../tests/desktop_speech_test.cpp recognition.cpp keywords.cpp voice.cpp)
    target_include_directories(vat_desktop_speech_tests PRIVATE .)
    target_link_libraries(vat_desktop_speech_tests PRIVATE vat_core SDL2::SDL2 whisper vat_sherpa)
    add_test(NAME vat_desktop_speech_tests
        COMMAND vat_desktop_speech_tests "${CMAKE_CURRENT_SOURCE_DIR}")
    add_executable(vat_save_tests ../tests/desktop_save_test.mm save.mm)
    set_target_properties(vat_save_tests PROPERTIES OBJCXX_STANDARD 17 OBJCXX_STANDARD_REQUIRED YES)
    target_include_directories(vat_save_tests PRIVATE .)
    target_link_libraries(vat_save_tests PRIVATE vat_core "-framework Foundation")
    add_test(NAME vat_save_tests COMMAND vat_save_tests)

    add_executable(vat_diagnostics_tests ../tests/desktop_diagnostics_test.cpp diagnostics.cpp)
    target_compile_features(vat_diagnostics_tests PRIVATE cxx_std_17)
    set_target_properties(vat_diagnostics_tests PROPERTIES CXX_EXTENSIONS OFF)
    target_include_directories(vat_diagnostics_tests PRIVATE .)
    add_test(NAME vat_diagnostics_tests COMMAND vat_diagnostics_tests)

    add_executable(vat_synth_tests ../tests/desktop_synth_test.cpp synth.cpp)
    target_compile_features(vat_synth_tests PRIVATE cxx_std_17)
    set_target_properties(vat_synth_tests PROPERTIES CXX_EXTENSIONS OFF)
    target_include_directories(vat_synth_tests PRIVATE .)
    target_link_libraries(vat_synth_tests PRIVATE SDL2::SDL2)
    add_test(NAME vat_synth_tests COMMAND vat_synth_tests)

    set(speech_fixtures "${PROJECT_SOURCE_DIR}/tests/fixtures/speech")
    add_test(NAME vat_local_recognition_tests COMMAND vat_desktop_speech_tests
        "$<TARGET_BUNDLE_CONTENT_DIR:vat_desktop>/Resources" "${VAT_SPEECH_MODEL}"
        "${speech_fixtures}/rain.wav" "${speech_fixtures}/alternate-rain.wav"
        "${speech_fixtures}/cold-phrase.wav" "${speech_fixtures}/unknown.wav"
        "${speech_fixtures}/feed.wav" "${speech_fixtures}/wake.wav"
        "${speech_fixtures}/no.wav" "${speech_fixtures}/yes.wav"
    )
    if(VAT_DIALOGUE)
        add_executable(vat_dialogue_tests ../tests/desktop_dialogue_test.cpp dialogue.cpp synth.cpp voice.cpp)
        target_include_directories(vat_dialogue_tests PRIVATE .)
        target_link_libraries(vat_dialogue_tests PRIVATE vat_core SDL2::SDL2)
        add_test(NAME vat_dialogue_tests COMMAND vat_dialogue_tests
            "$<TARGET_BUNDLE_CONTENT_DIR:vat_desktop>/Resources"
            "${bundle_runner}/llama-completion" "${VAT_DIALOGUE_MODEL}"
        )
    endif()
endif()
