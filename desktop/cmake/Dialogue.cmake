option(VAT_DIALOGUE "Bundle the local stage-3 dialogue model" ON)
if(NOT VAT_DIALOGUE)
    return()
endif()

FetchContent_Declare(llama_runner
    URL https://github.com/ggml-org/llama.cpp/releases/download/b13691/llama-b13691-bin-macos-arm64.tar.gz
    URL_HASH SHA256=c5b336a1c5f40f747e706a44837195e8382eb075d06d8126f9292ecd08f2ad9d
)
FetchContent_MakeAvailable(llama_runner)

set(model_name qwen2.5-0.5b-instruct-q4_k_m.gguf)
set(VAT_DIALOGUE_MODEL "${CMAKE_BINARY_DIR}/models/${model_name}" CACHE FILEPATH
    "Qwen2.5-0.5B-Instruct Q4_K_M model")
set(dialogue_hash 74a4da8c9fdbcd15bd1f6d01d621410d31c6fc00986f5eb687824e7b93d7a9db)
if(NOT EXISTS "${VAT_DIALOGUE_MODEL}")
    file(DOWNLOAD
        https://huggingface.co/Qwen/Qwen2.5-0.5B-Instruct-GGUF/resolve/main/${model_name}
        "${VAT_DIALOGUE_MODEL}.download"
        EXPECTED_HASH SHA256=${dialogue_hash}
        INACTIVITY_TIMEOUT 60
        SHOW_PROGRESS
    )
    file(RENAME "${VAT_DIALOGUE_MODEL}.download" "${VAT_DIALOGUE_MODEL}")
endif()
file(SHA256 "${VAT_DIALOGUE_MODEL}" local_dialogue_hash)
if(NOT local_dialogue_hash STREQUAL dialogue_hash)
    message(FATAL_ERROR "The local dialogue model did not match the expected checksum.")
endif()

set(runner_files llama-completion libllama-completion-impl.dylib libllama-common.1.dylib
    libllama.1.dylib libggml.1.dylib libggml-base.1.dylib libggml-blas.1.dylib
    libggml-cpu.1.dylib libggml-metal.1.dylib libggml-rpc.1.dylib LICENSE)
set(runner_paths)
foreach(runner_file IN LISTS runner_files)
    list(APPEND runner_paths "${llama_runner_SOURCE_DIR}/${runner_file}")
endforeach()

set_source_files_properties("${VAT_DIALOGUE_MODEL}" PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
target_sources(vat_desktop PRIVATE "${VAT_DIALOGUE_MODEL}")
set(bundle_runner "$<TARGET_BUNDLE_CONTENT_DIR:vat_desktop>/Resources/dialogue")
add_custom_command(TARGET vat_desktop POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${bundle_runner}"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different ${runner_paths} "${bundle_runner}"
    VERBATIM
)
