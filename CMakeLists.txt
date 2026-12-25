cmake_minimum_required(VERSION 3.16)
project(brain_in_vat LANGUAGES CXX)

add_library(vat_core core/brain.cpp)
target_include_directories(vat_core PUBLIC core)
target_compile_features(vat_core PUBLIC cxx_std_17)
set_target_properties(vat_core PROPERTIES CXX_EXTENSIONS OFF)

include(CTest)
if(BUILD_TESTING)
    add_executable(vat_core_tests tests/brain_test.cpp)
    target_link_libraries(vat_core_tests PRIVATE vat_core)
    add_test(NAME vat_core_tests COMMAND vat_core_tests)
endif()

option(VAT_DESKTOP "Build the macOS desktop simulator" OFF)
if(VAT_DESKTOP)
    add_subdirectory(desktop)
endif()
