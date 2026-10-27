cmake_minimum_required(VERSION 3.25)

if(POLICY CMP0167)
    cmake_policy(SET CMP0167 NEW)
endif()

project(ir_search_and_track VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Boost REQUIRED COMPONENTS system)
find_package(OpenCV REQUIRED COMPONENTS core imgproc)
find_package(GTest CONFIG REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)
find_package(spdlog CONFIG REQUIRED)

add_subdirectory(vendor/ams-interfaces/irmel)
add_subdirectory(vendor/ams-interfaces/mel)



add_library(ir_search_detector
    src/AngleMapper.cpp
    src/Application.cpp
    src/C2Client.cpp
    src/Config.cpp
    src/Detector.cpp
    src/ImageFrameQueue.cpp
    src/IrMelBufferPool.cpp
    src/IrMelLoader.cpp
    src/Logging.cpp
    src/QueuedImage.cpp
    src/RuntimeControl.cpp
)
add_library(ir_search::detector ALIAS ir_search_detector)

target_include_directories(ir_search_detector
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_link_libraries(ir_search_detector
    PUBLIC
        ${OpenCV_LIBS}
        nlohmann_json::nlohmann_json
        spdlog::spdlog
        irmel
        mel
        
    PRIVATE
        Boost::headers
        Boost::system
        ${CMAKE_DL_LIBS}
)

target_compile_options(ir_search_detector PRIVATE
    $<$<CXX_COMPILER_ID:GNU,Clang>:-Wall -Wextra -Wpedantic -Werror>
)

add_executable(ir-search-and-track
    src/main.cpp
)

target_link_libraries(ir-search-and-track
    PRIVATE
        ir_search::detector
)

target_compile_options(ir-search-and-track PRIVATE
    $<$<CXX_COMPILER_ID:GNU,Clang>:-Wall -Wextra -Wpedantic -Werror>
)

add_executable(ir-mel-dlopen-smoke
    scripts/ir_mel_dlopen_smoke.cpp
)

target_link_libraries(ir-mel-dlopen-smoke
    PRIVATE
        spdlog::spdlog
        ${CMAKE_DL_LIBS}
)

target_compile_options(ir-mel-dlopen-smoke PRIVATE
    $<$<CXX_COMPILER_ID:GNU,Clang>:-Wall -Wextra -Wpedantic -Werror>
)

add_executable(irst-owp-fixture
    scripts/owp_fixture.cpp
)

target_link_libraries(irst-owp-fixture
    PRIVATE
        Boost::headers
        Boost::system
        spdlog::spdlog
)

target_compile_options(irst-owp-fixture PRIVATE
    $<$<CXX_COMPILER_ID:GNU,Clang>:-Wall -Wextra -Wpedantic -Werror>
)

enable_testing()

find_file(TEST_IR_MEL_MISSING_SYMBOL_LIBRARY
    NAMES libc.so.6 libm.so.6
    PATHS /lib /lib64 /usr/lib /usr/lib64 /usr/lib/aarch64-linux-gnu /lib/aarch64-linux-gnu
    REQUIRED
)

add_library(test_ir_mel_factory_success SHARED
    tests/test_ir_mel_factory_success.cpp
)
target_link_libraries(test_ir_mel_factory_success
    PRIVATE
        irmel
        mel
        
)
target_compile_options(test_ir_mel_factory_success PRIVATE
    $<$<CXX_COMPILER_ID:GNU,Clang>:-Wall -Wextra -Wpedantic -Werror>
)

add_library(test_ir_mel_factory_null SHARED
    tests/test_ir_mel_factory_null.cpp
)
target_link_libraries(test_ir_mel_factory_null
    PRIVATE
        irmel
        mel
        
)
target_compile_options(test_ir_mel_factory_null PRIVATE
    $<$<CXX_COMPILER_ID:GNU,Clang>:-Wall -Wextra -Wpedantic -Werror>
)

add_library(test_ir_mel_factory_init_fail SHARED
    tests/test_ir_mel_factory_init_fail.cpp
)
target_link_libraries(test_ir_mel_factory_init_fail
    PRIVATE
        irmel
        mel
        
)
target_compile_options(test_ir_mel_factory_init_fail PRIVATE
    $<$<CXX_COMPILER_ID:GNU,Clang>:-Wall -Wextra -Wpedantic -Werror>
)

add_library(test_ir_mel_factory_missing_caps SHARED
    tests/test_ir_mel_factory_missing_caps.cpp
)
target_link_libraries(test_ir_mel_factory_missing_caps
    PRIVATE
        irmel
        mel
        
)
target_compile_options(test_ir_mel_factory_missing_caps PRIVATE
    $<$<CXX_COMPILER_ID:GNU,Clang>:-Wall -Wextra -Wpedantic -Werror>
)

add_library(test_ir_mel_factory_not_mono SHARED
    tests/test_ir_mel_factory_image_format_failure.cpp
)
target_link_libraries(test_ir_mel_factory_not_mono
    PRIVATE
        irmel
        mel
        
)
target_compile_definitions(test_ir_mel_factory_not_mono PRIVATE TEST_IR_MEL_NOT_MONO)
target_compile_options(test_ir_mel_factory_not_mono PRIVATE
    $<$<CXX_COMPILER_ID:GNU,Clang>:-Wall -Wextra -Wpedantic -Werror>
)

add_library(test_ir_mel_factory_not_8bit SHARED
    tests/test_ir_mel_factory_image_format_failure.cpp
)
target_link_libraries(test_ir_mel_factory_not_8bit
    PRIVATE
        irmel
        mel
        
)
target_compile_definitions(test_ir_mel_factory_not_8bit PRIVATE TEST_IR_MEL_NOT_8BIT)
target_compile_options(test_ir_mel_factory_not_8bit PRIVATE
    $<$<CXX_COMPILER_ID:GNU,Clang>:-Wall -Wextra -Wpedantic -Werror>
)

add_library(test_ir_mel_factory_null_c2 SHARED
    tests/test_ir_mel_factory_null_c2.cpp
)
target_link_libraries(test_ir_mel_factory_null_c2
    PRIVATE
        irmel
        mel
        
)
target_compile_options(test_ir_mel_factory_null_c2 PRIVATE
    $<$<CXX_COMPILER_ID:GNU,Clang>:-Wall -Wextra -Wpedantic -Werror>
)

add_library(test_ir_mel_factory_operate_reject SHARED
    tests/test_ir_mel_factory_operate_failure.cpp
)
target_link_libraries(test_ir_mel_factory_operate_reject
    PRIVATE
        irmel
        mel
        
)
target_compile_definitions(test_ir_mel_factory_operate_reject
    PRIVATE
        TEST_IR_MEL_OPERATE_REJECT
)
target_compile_options(test_ir_mel_factory_operate_reject PRIVATE
    $<$<CXX_COMPILER_ID:GNU,Clang>:-Wall -Wextra -Wpedantic -Werror>
)

add_library(test_ir_mel_factory_operate_null SHARED
    tests/test_ir_mel_factory_operate_failure.cpp
)
target_link_libraries(test_ir_mel_factory_operate_null
    PRIVATE
        irmel
        mel
        
)
target_compile_definitions(test_ir_mel_factory_operate_null
    PRIVATE
        TEST_IR_MEL_OPERATE_NULL
)
target_compile_options(test_ir_mel_factory_operate_null PRIVATE
    $<$<CXX_COMPILER_ID:GNU,Clang>:-Wall -Wextra -Wpedantic -Werror>
)

add_library(test_ir_mel_factory_operate_timeout SHARED
    tests/test_ir_mel_factory_operate_failure.cpp
)
target_link_libraries(test_ir_mel_factory_operate_timeout
    PRIVATE
        irmel
        mel
        
)
target_compile_definitions(test_ir_mel_factory_operate_timeout
    PRIVATE
        TEST_IR_MEL_OPERATE_TIMEOUT
)
target_compile_options(test_ir_mel_factory_operate_timeout PRIVATE
    $<$<CXX_COMPILER_ID:GNU,Clang>:-Wall -Wextra -Wpedantic -Werror>
)

add_library(test_ir_mel_exports_valid SHARED
    tests/test_ir_mel_exports_valid.cpp
)
target_compile_options(test_ir_mel_exports_valid PRIVATE
    $<$<CXX_COMPILER_ID:GNU,Clang>:-Wall -Wextra -Wpedantic -Werror>
)

add_library(test_ir_mel_exports_missing SHARED
    tests/test_ir_mel_exports_missing.cpp
)
target_compile_options(test_ir_mel_exports_missing PRIVATE
    $<$<CXX_COMPILER_ID:GNU,Clang>:-Wall -Wextra -Wpedantic -Werror>
)

add_library(test_ir_mel_exports_unexpected SHARED
    tests/test_ir_mel_exports_unexpected.cpp
)
target_compile_options(test_ir_mel_exports_unexpected PRIVATE
    $<$<CXX_COMPILER_ID:GNU,Clang>:-Wall -Wextra -Wpedantic -Werror>
)

add_executable(detector_tests
    tests/test_angle_mapper.cpp
    tests/test_application.cpp
    tests/test_c2_client.cpp
    tests/test_config.cpp
    tests/test_detector.cpp
    tests/test_image_frame_queue.cpp
    tests/test_ir_mel_buffer_pool.cpp
    tests/test_ir_mel_loader.cpp
    tests/test_logging.cpp
    tests/test_owp_fixture.cpp
    tests/test_queued_image.cpp
    tests/test_runtime_control.cpp
)

target_link_libraries(detector_tests
    PRIVATE
        ir_search::detector
        Boost::headers
        Boost::system
        GTest::gtest_main
)

target_compile_options(detector_tests PRIVATE
    $<$<CXX_COMPILER_ID:GNU,Clang>:-Wall -Wextra -Wpedantic -Werror>
)

target_compile_definitions(detector_tests
    PRIVATE
        TEST_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures"
        TEST_IR_MEL_MISSING_SYMBOL_LIBRARY="${TEST_IR_MEL_MISSING_SYMBOL_LIBRARY}"
        TEST_IR_MEL_SUCCESS_LIBRARY="$<TARGET_FILE:test_ir_mel_factory_success>"
        TEST_IR_MEL_NULL_LIBRARY="$<TARGET_FILE:test_ir_mel_factory_null>"
        TEST_IR_MEL_NULL_C2_LIBRARY="$<TARGET_FILE:test_ir_mel_factory_null_c2>"
        TEST_IR_MEL_INIT_FAIL_LIBRARY="$<TARGET_FILE:test_ir_mel_factory_init_fail>"
        TEST_IR_MEL_MISSING_CAPS_LIBRARY="$<TARGET_FILE:test_ir_mel_factory_missing_caps>"
        TEST_IR_MEL_NOT_MONO_LIBRARY="$<TARGET_FILE:test_ir_mel_factory_not_mono>"
        TEST_IR_MEL_NOT_8BIT_LIBRARY="$<TARGET_FILE:test_ir_mel_factory_not_8bit>"
        TEST_IR_MEL_OPERATE_REJECT_LIBRARY="$<TARGET_FILE:test_ir_mel_factory_operate_reject>"
        TEST_IR_MEL_OPERATE_NULL_LIBRARY="$<TARGET_FILE:test_ir_mel_factory_operate_null>"
        TEST_IR_MEL_OPERATE_TIMEOUT_LIBRARY="$<TARGET_FILE:test_ir_mel_factory_operate_timeout>"
)
add_dependencies(detector_tests
    test_ir_mel_factory_success
    test_ir_mel_factory_null
    test_ir_mel_factory_null_c2
    test_ir_mel_factory_init_fail
    test_ir_mel_factory_missing_caps
    test_ir_mel_factory_not_mono
    test_ir_mel_factory_not_8bit
    test_ir_mel_factory_operate_reject
    test_ir_mel_factory_operate_null
    test_ir_mel_factory_operate_timeout
)

add_test(NAME detector_tests COMMAND detector_tests)

add_test(
    NAME ir_mel_artifact_validation_tests
    COMMAND bash
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_ir_mel_artifact_validation.sh"
        "${CMAKE_CURRENT_SOURCE_DIR}/scripts/validate_ir_mel.sh"
        "$<TARGET_FILE:test_ir_mel_exports_valid>"
        "$<TARGET_FILE:test_ir_mel_exports_missing>"
        "$<TARGET_FILE:test_ir_mel_exports_unexpected>"
        "${CMAKE_CURRENT_SOURCE_DIR}/Makefile"
)

# --- Doxygen Documentation ---
find_package(Doxygen OPTIONAL_COMPONENTS dot)
if(DOXYGEN_FOUND)
    set(DOXYGEN_OUTPUT_DIRECTORY ${PROJECT_SOURCE_DIR}/docs/api)
    # If Doxyfile.in exists, doxygen_add_docs will use it as a template automatically.
    doxygen_add_docs(docs
        ${PROJECT_SOURCE_DIR}/src
        ${PROJECT_SOURCE_DIR}/README.md
        WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}
        COMMENT "Generating API documentation with Doxygen"
    )
endif()
