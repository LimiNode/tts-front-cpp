cmake_minimum_required(VERSION 3.16)
project(tts-front-cpp VERSION 0.2.7 LANGUAGES CXX)

option(TTS_FRONT_BUILD_TESTS "Build tests" ON)
option(TTS_FRONT_BUILD_EXAMPLES "Build examples" ON)
option(TTS_FRONT_BUILD_BENCHMARKS "Build benchmarks" ON)
option(TTS_FRONT_ENABLE_ONNX_STRESS "Build the private Silero ONNX backend" OFF)
set(TTS_FRONT_ONNX_RUNTIME_ROOT "" CACHE PATH "ONNX Runtime C/C++ package root")
set(TTS_FRONT_CLANG_FORMAT "" CACHE STRING "clang-format executable for format targets")

file(GLOB_RECURSE TTS_FRONT_FORMAT_SOURCES CONFIGURE_DEPENDS
  "${CMAKE_CURRENT_SOURCE_DIR}/src/*.h"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/*.hpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/tests/*.h"
  "${CMAKE_CURRENT_SOURCE_DIR}/tests/*.hpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/tests/*.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/examples/*.h"
  "${CMAKE_CURRENT_SOURCE_DIR}/examples/*.hpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/examples/*.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/benchmarks/*.h"
  "${CMAKE_CURRENT_SOURCE_DIR}/benchmarks/*.hpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/benchmarks/*.cpp")
if(NOT TTS_FRONT_CLANG_FORMAT)
  find_program(TTS_FRONT_CLANG_FORMAT clang-format)
endif()
if(TTS_FRONT_CLANG_FORMAT)
  add_custom_target(format
    COMMAND ${TTS_FRONT_CLANG_FORMAT} -i ${TTS_FRONT_FORMAT_SOURCES}
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
    COMMENT "Formatting C++ sources with clang-format")
  add_custom_target(format-check
    COMMAND ${TTS_FRONT_CLANG_FORMAT} --dry-run --Werror ${TTS_FRONT_FORMAT_SOURCES}
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
    COMMENT "Checking C++ formatting with clang-format")
else()
  add_custom_target(format
    COMMAND ${CMAKE_COMMAND} -E echo "clang-format was not found; install it or set TTS_FRONT_CLANG_FORMAT"
    COMMAND ${CMAKE_COMMAND} -E false)
  add_custom_target(format-check
    COMMAND ${CMAKE_COMMAND} -E echo "clang-format was not found; install it or set TTS_FRONT_CLANG_FORMAT"
    COMMAND ${CMAKE_COMMAND} -E false)
endif()

add_library(tts_front
    src/tts_front/frontend.cpp
    src/tts_front/dictionary/pronunciation_dictionary.cpp
    src/tts_front/core/utf8.cpp
    src/tts_front/core/utf8_document.cpp
    src/tts_front/core/mapped_text.cpp
    src/tts_front/core/edit_script.cpp
    src/tts_front/core/spacing.cpp
    src/tts_front/core/tokenization.cpp
    src/tts_front/core/text/codepoint_classification.cpp
    src/tts_front/core/numeric_scanner.cpp
    src/tts_front/core/numeric_scanner_structure.cpp
    src/tts_front/core/source_range_index.cpp
    src/tts_front/core/normalization_support.cpp
    src/tts_front/normalization/admission.cpp
    src/tts_front/technical/admission.cpp
    src/tts_front/normalization/malformed_admission.cpp
    src/tts_front/normalization/grouped_numbers.cpp
    src/tts_front/normalization/mixed_language.cpp
    src/tts_front/normalization/normalizer_support.cpp
    src/tts_front/normalization/language_detection.cpp
    src/tts_front/language/mixed_numeric.cpp
    src/tts_front/language/english/numbers.cpp
    src/tts_front/language/english/admission.cpp
    src/tts_front/language/english/patterns.cpp
    src/tts_front/language/english/normalizer.cpp
    src/tts_front/language/english/mixed_candidates.cpp
    src/tts_front/language/english/technical_pronunciation.cpp
    src/tts_front/language/russian/numbers.cpp
    src/tts_front/language/russian/admission.cpp
    src/tts_front/language/russian/patterns.cpp
    src/tts_front/language/russian/formatters.cpp
    src/tts_front/language/russian/normalizer.cpp
    src/tts_front/language/russian/initialisms.cpp
    src/tts_front/language/russian/mixed_candidates.cpp
    src/tts_front/language/russian/technical_pronunciation.cpp
    src/tts_front/backend/silero/silero_asset_hash.cpp
    src/tts_front/backend/silero/silero_bundle.cpp
    src/tts_front/backend/silero/silero_sentence.cpp
    src/tts_front/backend/silero/silero_stress_backend.cpp
    src/tts_front/technical/patterns.cpp
)
add_library(TtsFront::tts_front ALIAS tts_front)
target_compile_features(tts_front PUBLIC cxx_std_17)
target_include_directories(tts_front PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/src>
    $<INSTALL_INTERFACE:include>)
if(MSVC)
  target_compile_options(tts_front PRIVATE /W4 /permissive- /utf-8)
else()
  target_compile_options(tts_front PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(TTS_FRONT_ENABLE_ONNX_STRESS)
  if(NOT TTS_FRONT_ONNX_RUNTIME_ROOT)
    message(FATAL_ERROR
            "TTS_FRONT_ENABLE_ONNX_STRESS requires TTS_FRONT_ONNX_RUNTIME_ROOT")
  endif()
  find_path(TTS_FRONT_ONNX_RUNTIME_INCLUDE_DIR
            NAMES onnxruntime_cxx_api.h
            PATHS "${TTS_FRONT_ONNX_RUNTIME_ROOT}/include"
            NO_DEFAULT_PATH)
  find_library(TTS_FRONT_ONNX_RUNTIME_LIBRARY
               NAMES onnxruntime
               PATHS "${TTS_FRONT_ONNX_RUNTIME_ROOT}/lib"
               NO_DEFAULT_PATH)
  if(NOT TTS_FRONT_ONNX_RUNTIME_INCLUDE_DIR OR NOT TTS_FRONT_ONNX_RUNTIME_LIBRARY)
    message(FATAL_ERROR
            "TTS_FRONT_ONNX_RUNTIME_ROOT must contain include/onnxruntime_cxx_api.h and lib/onnxruntime")
  endif()
  target_sources(tts_front PRIVATE src/tts_front/backend/silero/silero_ort_session_owner.cpp)
  target_compile_definitions(tts_front PRIVATE TTS_FRONT_ENABLE_ONNX_STRESS=1)
  target_include_directories(tts_front PRIVATE "${TTS_FRONT_ONNX_RUNTIME_INCLUDE_DIR}")
  target_link_libraries(tts_front PRIVATE "${TTS_FRONT_ONNX_RUNTIME_LIBRARY}")
endif()

function(tts_front_configure_target target)
  if(MSVC)
    target_compile_options(${target} PRIVATE /utf-8)
  endif()
endfunction()

include(GNUInstallDirs)
install(TARGETS tts_front EXPORT TtsFrontTargets
  ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
  LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
  RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES src/tts_front.hpp DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT TtsFrontTargets NAMESPACE TtsFront:: DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/TtsFront)
include(CMakePackageConfigHelpers)
write_basic_package_version_file(${CMAKE_CURRENT_BINARY_DIR}/TtsFrontConfigVersion.cmake
  VERSION ${PROJECT_VERSION} COMPATIBILITY SameMajorVersion)
configure_package_config_file(cmake/TtsFrontConfig.cmake.in
  ${CMAKE_CURRENT_BINARY_DIR}/TtsFrontConfig.cmake INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/TtsFront)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/TtsFrontConfig.cmake ${CMAKE_CURRENT_BINARY_DIR}/TtsFrontConfigVersion.cmake
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/TtsFront)

if(TTS_FRONT_BUILD_TESTS)
  enable_testing()
  find_package(Python3 COMPONENTS Interpreter REQUIRED)
  add_test(NAME tts_front_quality_corpus_sync
           COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/generate_quality_corpus.py --check)
  add_test(NAME tts_front_quality_release_archive
           COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/check_quality_archive.py)
  add_executable(tts_front_tests tests/text_frontend_tests.cpp)
  tts_front_configure_target(tts_front_tests)
  target_link_libraries(tts_front_tests PRIVATE TtsFront::tts_front)
  target_compile_definitions(tts_front_tests PRIVATE TTS_FRONT_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  add_test(NAME tts_front_tests COMMAND tts_front_tests)
  add_executable(tts_front_signed_colon_tests tests/signed_colon_tests.cpp)
  tts_front_configure_target(tts_front_signed_colon_tests)
  target_include_directories(tts_front_signed_colon_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
  target_link_libraries(tts_front_signed_colon_tests PRIVATE TtsFront::tts_front)
  add_test(NAME tts_front_signed_colon_tests COMMAND tts_front_signed_colon_tests)
  add_executable(tts_front_fixture_tests tests/fixture_tests.cpp)
  tts_front_configure_target(tts_front_fixture_tests)
  target_link_libraries(tts_front_fixture_tests PRIVATE TtsFront::tts_front)
  target_compile_definitions(tts_front_fixture_tests PRIVATE TTS_FRONT_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  add_test(NAME tts_front_fixture_tests COMMAND tts_front_fixture_tests)
  add_executable(tts_front_quality_corpus_audit tests/quality_corpus_audit.cpp)
  tts_front_configure_target(tts_front_quality_corpus_audit)
  target_link_libraries(tts_front_quality_corpus_audit PRIVATE TtsFront::tts_front)
  target_compile_definitions(tts_front_quality_corpus_audit PRIVATE TTS_FRONT_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  add_test(NAME tts_front_quality_corpus_audit COMMAND tts_front_quality_corpus_audit)
  add_executable(tts_front_quality_archive_smoke tests/quality_archive_smoke.cpp)
  tts_front_configure_target(tts_front_quality_archive_smoke)
  target_link_libraries(tts_front_quality_archive_smoke PRIVATE TtsFront::tts_front)
  target_compile_definitions(tts_front_quality_archive_smoke PRIVATE TTS_FRONT_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  add_test(NAME tts_front_quality_archive_smoke COMMAND tts_front_quality_archive_smoke)
  add_test(NAME tts_front_quality_v021_archive
           COMMAND tts_front_quality_archive_smoke v0.2.1)
  add_test(NAME tts_front_quality_v022_archive
           COMMAND tts_front_quality_archive_smoke --strict v0.2.2)
  add_executable(tts_front_header_self_test tests/header_self_contained.cpp)
  tts_front_configure_target(tts_front_header_self_test)
  target_link_libraries(tts_front_header_self_test PRIVATE TtsFront::tts_front)
  target_compile_definitions(tts_front_header_self_test PRIVATE TTS_FRONT_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  add_test(NAME tts_front_header_self_test COMMAND tts_front_header_self_test)
  add_library(tts_front_umbrella_headers_objects OBJECT
    tests/umbrella_core.cpp
    tests/umbrella_language.cpp
    tests/umbrella_language_english.cpp
    tests/umbrella_language_russian.cpp
    tests/umbrella_normalization.cpp
    tests/umbrella_serialization.cpp
    tests/umbrella_technical.cpp)
  tts_front_configure_target(tts_front_umbrella_headers_objects)
  target_link_libraries(tts_front_umbrella_headers_objects PRIVATE TtsFront::tts_front)
  add_executable(tts_front_umbrella_headers_test tests/umbrella_headers.cpp
    $<TARGET_OBJECTS:tts_front_umbrella_headers_objects>)
  tts_front_configure_target(tts_front_umbrella_headers_test)
  target_link_libraries(tts_front_umbrella_headers_test PRIVATE TtsFront::tts_front)
  add_test(NAME tts_front_umbrella_headers_test COMMAND tts_front_umbrella_headers_test)
  add_executable(tts_front_silero_asset_hash_tests tests/silero_asset_hash_tests.cpp)
  tts_front_configure_target(tts_front_silero_asset_hash_tests)
  target_include_directories(tts_front_silero_asset_hash_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
  target_link_libraries(tts_front_silero_asset_hash_tests PRIVATE TtsFront::tts_front)
  add_test(NAME tts_front_silero_asset_hash_tests COMMAND tts_front_silero_asset_hash_tests)
  add_executable(tts_front_silero_bundle_tests tests/silero_bundle_tests.cpp)
  tts_front_configure_target(tts_front_silero_bundle_tests)
  target_include_directories(tts_front_silero_bundle_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
  target_link_libraries(tts_front_silero_bundle_tests PRIVATE TtsFront::tts_front)
  if(TTS_FRONT_ENABLE_ONNX_STRESS)
    target_compile_definitions(tts_front_silero_bundle_tests PRIVATE TTS_FRONT_ENABLE_ONNX_STRESS=1)
  endif()
  add_test(NAME tts_front_silero_bundle_tests COMMAND tts_front_silero_bundle_tests)
  add_executable(tts_front_technical_boundary_tests
    tests/technical_boundary.cpp
    src/tts_front/core/utf8.cpp
    src/tts_front/core/utf8_document.cpp
    src/tts_front/core/mapped_text.cpp
    src/tts_front/core/edit_script.cpp
    src/tts_front/core/numeric_scanner.cpp
    src/tts_front/core/numeric_scanner_structure.cpp
    src/tts_front/core/source_range_index.cpp
    src/tts_front/core/normalization_support.cpp
    src/tts_front/core/text/codepoint_classification.cpp
    src/tts_front/technical/admission.cpp
    src/tts_front/technical/patterns.cpp)
  tts_front_configure_target(tts_front_technical_boundary_tests)
  target_compile_features(tts_front_technical_boundary_tests PRIVATE cxx_std_17)
  target_include_directories(tts_front_technical_boundary_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
  add_test(NAME tts_front_technical_boundary_tests COMMAND tts_front_technical_boundary_tests)
  add_executable(tts_front_technical_scanner_tests tests/technical_scanner_tests.cpp)
  tts_front_configure_target(tts_front_technical_scanner_tests)
  target_link_libraries(tts_front_technical_scanner_tests PRIVATE TtsFront::tts_front)
  add_test(NAME tts_front_technical_scanner_tests COMMAND tts_front_technical_scanner_tests)
  add_executable(tts_front_russian_typed_prepass_tests tests/russian_typed_prepass_tests.cpp)
  tts_front_configure_target(tts_front_russian_typed_prepass_tests)
  target_link_libraries(tts_front_russian_typed_prepass_tests PRIVATE TtsFront::tts_front)
  add_test(NAME tts_front_russian_typed_prepass_tests
           COMMAND tts_front_russian_typed_prepass_tests)
  set_tests_properties(tts_front_russian_typed_prepass_tests PROPERTIES TIMEOUT 30)
  add_executable(tts_front_typed_candidate_ownership_tests tests/typed_candidate_ownership_tests.cpp)
  tts_front_configure_target(tts_front_typed_candidate_ownership_tests)
  target_link_libraries(tts_front_typed_candidate_ownership_tests PRIVATE TtsFront::tts_front)
  add_test(NAME tts_front_typed_candidate_ownership_tests
           COMMAND tts_front_typed_candidate_ownership_tests)
  add_executable(tts_front_russian_money_tests tests/russian_money_tests.cpp)
  tts_front_configure_target(tts_front_russian_money_tests)
  target_link_libraries(tts_front_russian_money_tests PRIVATE TtsFront::tts_front)
  add_test(NAME tts_front_russian_money_tests COMMAND tts_front_russian_money_tests)
  add_executable(tts_front_russian_admission_parity_tests
                 tests/russian_admission_parity_tests.cpp)
  tts_front_configure_target(tts_front_russian_admission_parity_tests)
  target_link_libraries(tts_front_russian_admission_parity_tests PRIVATE TtsFront::tts_front)
  add_test(NAME tts_front_russian_admission_parity_tests
           COMMAND tts_front_russian_admission_parity_tests)
  set_tests_properties(tts_front_russian_admission_parity_tests PROPERTIES TIMEOUT 30)
  add_executable(tts_front_numeric_scan_cursor_tests tests/numeric_scan_cursor_tests.cpp)
  tts_front_configure_target(tts_front_numeric_scan_cursor_tests)
  target_link_libraries(tts_front_numeric_scan_cursor_tests PRIVATE TtsFront::tts_front)
  add_test(NAME tts_front_numeric_scan_cursor_tests COMMAND tts_front_numeric_scan_cursor_tests)
  set_tests_properties(tts_front_numeric_scan_cursor_tests PROPERTIES TIMEOUT 30)
  # Standalone differential harness: takes an output path, not a CTest oracle.
  add_executable(tts_front_public_result_probe tests/public_result_probe.cpp)
  tts_front_configure_target(tts_front_public_result_probe)
  target_link_libraries(tts_front_public_result_probe PRIVATE TtsFront::tts_front)
  add_test(NAME tts_front_public_probe_records
           COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/public_probe_records.py
                   $<TARGET_FILE:tts_front_public_result_probe>)
  add_executable(tts_front_numeric_chain_tests tests/numeric_chain_tests.cpp)
  tts_front_configure_target(tts_front_numeric_chain_tests)
  target_link_libraries(tts_front_numeric_chain_tests PRIVATE TtsFront::tts_front)
  foreach(surface plain mixed marked numbers slash percent digits digit_prefix word sentence complete complete_mixed complete_mark)
    foreach(mode ru en auto segment)
      add_test(NAME tts_front_numeric_chain_${surface}_${mode}
               COMMAND tts_front_numeric_chain_tests ${surface} ${mode})
      set_tests_properties(tts_front_numeric_chain_${surface}_${mode} PROPERTIES TIMEOUT 30)
    endforeach()
  endforeach()
  add_executable(tts_front_numeric_long_tests tests/numeric_long_tests.cpp)
  tts_front_configure_target(tts_front_numeric_long_tests)
  target_link_libraries(tts_front_numeric_long_tests PRIVATE TtsFront::tts_front)
  foreach(surface magnitude governed version tail decimal spacing)
    foreach(mode ru en auto segment)
      add_test(NAME tts_front_numeric_long_${surface}_${mode}
               COMMAND tts_front_numeric_long_tests ${surface} ${mode})
      set_tests_properties(tts_front_numeric_long_${surface}_${mode} PROPERTIES TIMEOUT 30)
    endforeach()
  endforeach()
  foreach(surface letters url identifier invalid_identifier mixed_url mixed_identifier)
    foreach(mode ru en auto segment)
      add_test(NAME tts_front_long_${surface}_${mode}
               COMMAND tts_front_technical_scanner_tests ${surface} ${mode})
      set_tests_properties(tts_front_long_${surface}_${mode} PROPERTIES TIMEOUT 30)
    endforeach()
  endforeach()
  if(TTS_FRONT_ENABLE_ONNX_STRESS)
    add_executable(tts_front_silero_sentence_probe tests/silero_sentence_probe.cpp)
    tts_front_configure_target(tts_front_silero_sentence_probe)
    target_include_directories(tts_front_silero_sentence_probe PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(tts_front_silero_sentence_probe PRIVATE TtsFront::tts_front)
    target_compile_definitions(tts_front_silero_sentence_probe PRIVATE TTS_FRONT_ENABLE_ONNX_STRESS=1)
  endif()
endif()
if(TTS_FRONT_BUILD_EXAMPLES)
  foreach(example normalize_ru normalize_en pronunciation_dictionary stress_demo)
    add_executable(${example} examples/${example}.cpp)
    tts_front_configure_target(${example})
    target_link_libraries(${example} PRIVATE TtsFront::tts_front)
  endforeach()
endif()
if(TTS_FRONT_BUILD_BENCHMARKS)
  add_executable(tts_front_benchmark benchmarks/normalize_benchmark.cpp)
  tts_front_configure_target(tts_front_benchmark)
  target_link_libraries(tts_front_benchmark PRIVATE TtsFront::tts_front)
  add_executable(tts_front_numeric_suffix_benchmark benchmarks/numeric_suffix_benchmark.cpp)
  tts_front_configure_target(tts_front_numeric_suffix_benchmark)
  target_link_libraries(tts_front_numeric_suffix_benchmark PRIVATE TtsFront::tts_front)
endif()
