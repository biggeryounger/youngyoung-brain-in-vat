if(NOT CMAKE_SYSTEM_PROCESSOR STREQUAL "arm64")
    message(FATAL_ERROR "The bundled offline speech stack currently targets Apple Silicon.")
endif()

set(sherpa_version v2.0.4)
set(sherpa_archive sherpa-onnx-${sherpa_version}-osx-arm64-shared-no-tts-lib)
set(sherpa_model sherpa-onnx-kws-zipformer-wenetspeech-3.3M-2024-01-01-mobile)
FetchContent_Declare(sherpa_lib
    URL https://github.com/k2-fsa/sherpa-onnx/releases/download/${sherpa_version}/${sherpa_archive}.tar.bz2
    URL_HASH SHA256=2862e2cbd00c5a94e1a939b48f56b9d15f3a7361535e63deb92937d1928539b5
)
FetchContent_Declare(sherpa_model
    URL https://github.com/k2-fsa/sherpa-onnx/releases/download/kws-models/${sherpa_model}.tar.bz2
    URL_HASH SHA256=b812a043aef628a6915f89cb9a94e55f8e87e89ff904b516f822d7e0a3e6de2b
)
FetchContent_MakeAvailable(sherpa_lib sherpa_model)

set(sherpa_header_dir "${CMAKE_BINARY_DIR}/sherpa-include")
set(sherpa_header "${sherpa_header_dir}/c-api.h")
if(NOT EXISTS "${sherpa_header}")
    file(DOWNLOAD
        https://raw.githubusercontent.com/k2-fsa/sherpa-onnx/${sherpa_version}/sherpa-onnx/c-api/c-api.h
        "${sherpa_header}.download"
        EXPECTED_HASH SHA256=584fab7e0a2e5efc2655fcf181f5949bf2fb506fbec0994c042cdf57b3ed277b
        INACTIVITY_TIMEOUT 30
    )
    file(RENAME "${sherpa_header}.download" "${sherpa_header}")
endif()
add_library(vat_sherpa SHARED IMPORTED)
set_target_properties(vat_sherpa PROPERTIES
    IMPORTED_LOCATION "${sherpa_lib_SOURCE_DIR}/lib/libsherpa-onnx-c-api.dylib"
    INTERFACE_INCLUDE_DIRECTORIES "${sherpa_header_dir}"
)
set(VAT_SHERPA_FRAMEWORKS
    "${sherpa_lib_SOURCE_DIR}/lib/libsherpa-onnx-c-api.dylib"
    "${sherpa_lib_SOURCE_DIR}/lib/libonnxruntime.dylib"
)
set(VAT_SHERPA_ASSETS
    "${sherpa_model_SOURCE_DIR}/encoder-epoch-12-avg-2-chunk-16-left-64.int8.onnx"
    "${sherpa_model_SOURCE_DIR}/decoder-epoch-12-avg-2-chunk-16-left-64.onnx"
    "${sherpa_model_SOURCE_DIR}/joiner-epoch-12-avg-2-chunk-16-left-64.int8.onnx"
    "${sherpa_model_SOURCE_DIR}/tokens.txt"
)
set_source_files_properties(${VAT_SHERPA_FRAMEWORKS} PROPERTIES MACOSX_PACKAGE_LOCATION Frameworks)
set_source_files_properties(${VAT_SHERPA_ASSETS} PROPERTIES MACOSX_PACKAGE_LOCATION Resources/kws)
