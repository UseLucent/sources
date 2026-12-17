# Test tree. No test framework dependency: each test is a tiny exe using check.h,
# registered with CTest. Keeps the dependency surface at zero (docs/DECISIONS.md D3).

add_library(clarity_check INTERFACE)
target_include_directories(clarity_check INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}")

find_package(nlohmann_json CONFIG REQUIRED)

# fixture reader (test-only; needs a json parser)
add_library(clarity_fixture_io STATIC parity/fixture_io.cpp)
target_link_libraries(clarity_fixture_io PUBLIC clarity_check nlohmann_json::nlohmann_json)

function(clarity_add_test target source)
    add_executable(${target} ${source})
    target_link_libraries(${target} PRIVATE clarity_check clarity_flags)
    add_test(NAME ${target} COMMAND ${target})
    set_tests_properties(${target} PROPERTIES
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/parity/fixtures")
endfunction()

# --- unit ------------------------------------------------------------------
clarity_add_test(unit_version_test unit/version_test.cpp)
target_link_libraries(unit_version_test PRIVATE clarity_core)

clarity_add_test(unit_timing_edge unit/timing_edge_test.cpp)
target_link_libraries(unit_timing_edge PRIVATE clarity_core winmm)

clarity_add_test(unit_protocol_vectors unit/protocol_vectors_test.cpp)
target_link_libraries(unit_protocol_vectors PRIVATE clarity_core)
target_compile_definitions(unit_protocol_vectors PRIVATE
    CLARITY_VECTORS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../protocol/vectors")

# C2: capture invariants (headless, injected screen + source) and the live smoke
# test against the real desktop. winmm: the worker tests mirror the runtime's
# timeBeginPeriod(1) (oracle main.py:2245-2252).
clarity_add_test(unit_capture_test unit/capture_test.cpp)
target_link_libraries(unit_capture_test PRIVATE clarity_engine winmm)

clarity_add_test(unit_capture_live_test unit/capture_live_test.cpp)
target_link_libraries(unit_capture_live_test PRIVATE clarity_engine winmm)

# --- parity (must fail loudly if the oracle moved) --------------------------
clarity_add_test(parity_aim_response parity/aim_response_parity.cpp)
target_link_libraries(parity_aim_response PRIVATE clarity_fixture_io clarity_engine)

clarity_add_test(parity_config parity/config_parity.cpp)
target_link_libraries(parity_config PRIVATE clarity_fixture_io clarity_core)

clarity_add_test(parity_colour_keycodes parity/colour_keycodes_parity.cpp)
target_link_libraries(parity_colour_keycodes PRIVATE clarity_fixture_io clarity_core)

clarity_add_test(parity_hwid parity/hwid_parity.cpp)
target_link_libraries(parity_hwid PRIVATE clarity_fixture_io clarity_core)

clarity_add_test(parity_model_crypto parity/model_crypto_parity.cpp)
target_link_libraries(parity_model_crypto PRIVATE clarity_fixture_io clarity_core)

clarity_add_test(parity_postprocess parity/postprocess_parity.cpp)
target_link_libraries(parity_postprocess PRIVATE clarity_fixture_io clarity_engine)

clarity_add_test(parity_tracker parity/tracker_parity.cpp)
target_link_libraries(parity_tracker PRIVATE clarity_fixture_io clarity_engine)

clarity_add_test(parity_autofire parity/autofire_parity.cpp)
target_link_libraries(parity_autofire PRIVATE clarity_fixture_io clarity_engine)

clarity_add_test(parity_sendinput parity/sendinput_parity.cpp)
target_link_libraries(parity_sendinput PRIVATE clarity_fixture_io clarity_engine)

clarity_add_test(parity_serial parity/serial_parity.cpp)
target_link_libraries(parity_serial PRIVATE clarity_fixture_io clarity_engine)

clarity_add_test(parity_udp_vpad parity/udp_vpad_parity.cpp)
target_link_libraries(parity_udp_vpad PRIVATE clarity_fixture_io clarity_engine ws2_32)

clarity_add_test(parity_preprocess parity/preprocess_parity.cpp)
target_link_libraries(parity_preprocess PRIVATE clarity_fixture_io clarity_engine)

clarity_add_test(parity_adapter_pick parity/adapter_pick_parity.cpp)
target_link_libraries(parity_adapter_pick PRIVATE clarity_fixture_io clarity_core dxgi)

clarity_add_test(unit_runtime_live unit/runtime_live_test.cpp)
target_link_libraries(unit_runtime_live PRIVATE clarity_engine)
set_tests_properties(unit_runtime_live PROPERTIES
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/..")

clarity_add_test(unit_annotate unit/annotate_test.cpp)
target_link_libraries(unit_annotate PRIVATE clarity_engine)

clarity_add_test(unit_runtime_loop unit/runtime_loop_test.cpp)
target_link_libraries(unit_runtime_loop PRIVATE clarity_engine)

clarity_add_test(unit_detect_rate unit/detect_rate_test.cpp)
target_link_libraries(unit_detect_rate PRIVATE clarity_engine)
set_tests_properties(unit_detect_rate PROPERTIES
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/..")

clarity_add_test(unit_inference_live unit/inference_live_test.cpp)
target_link_libraries(unit_inference_live PRIVATE clarity_engine)
set_tests_properties(unit_inference_live PROPERTIES
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/..")

clarity_add_test(parity_rawhid parity/rawhid_parity.cpp)
target_link_libraries(parity_rawhid PRIVATE clarity_fixture_io clarity_engine)

clarity_add_test(parity_usb_hid parity/usb_hid_parity.cpp)
target_link_libraries(parity_usb_hid PRIVATE clarity_fixture_io clarity_engine)

# fixture freshness: fails if the fixtures were not generated by the pinned oracle
add_test(NAME parity_fixture_commit
         COMMAND "${CMAKE_COMMAND}" -E echo "see tools/parity.ps1 for regeneration")

