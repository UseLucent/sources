cmake_minimum_required(VERSION 3.25)

project(clarity_v3_cpp
    VERSION 3.0.0
    DESCRIPTION "Clarity V3 - C++ client (loader + payload)"
    LANGUAGES CXX)

# ---------------------------------------------------------------------------
# Global settings
# ---------------------------------------------------------------------------
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT MSVC)
    message(WARNING "Only MSVC is supported (see docs/DECISIONS.md D5).")
endif()

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")

# Where the tier-1 dependency cache lives at runtime (docs/DECISIONS.md D8).
if(NOT DEFINED CLARITY_DEPS_DIR)
    set(CLARITY_DEPS_DIR "$ENV{LOCALAPPDATA}/Clarity/deps" CACHE PATH
        "Tier-1 dependency cache root (see docs/DECISIONS.md D8)")
endif()
message(STATUS "Tier-1 dependency cache: ${CLARITY_DEPS_DIR}")

# ---------------------------------------------------------------------------
# Options
# ---------------------------------------------------------------------------
option(CLARITY_BUILD_TESTS "Build parity/unit tests" ON)
option(CLARITY_WARNINGS_AS_ERRORS "Treat warnings as errors" OFF)
option(CLARITY_ENABLE_ASAN "Enable AddressSanitizer (Debug builds)" OFF)

add_library(clarity_flags INTERFACE)
# Windows header hygiene must be defined before ANY windows.h, so it lives here rather
# than in per-file #defines (which land after the project includes).
target_compile_definitions(clarity_flags INTERFACE WIN32_LEAN_AND_MEAN NOMINMAX)
if(MSVC)
    target_compile_options(clarity_flags INTERFACE
        /W4 /permissive- /Zc:__cplusplus /utf-8 /EHsc /MP)
    if(CLARITY_WARNINGS_AS_ERRORS)
        target_compile_options(clarity_flags INTERFACE /WX)
    endif()
    if(CLARITY_ENABLE_ASAN)
        target_compile_options(clarity_flags INTERFACE /fsanitize=address)
        target_link_options(clarity_flags INTERFACE /fsanitize=address)
    endif()
endif()

# ---------------------------------------------------------------------------
# dependencies
# ---------------------------------------------------------------------------
find_package(unofficial-sodium CONFIG REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)
find_package(spdlog CONFIG REQUIRED)

# ---------------------------------------------------------------------------
# core - shared plain logic used by both loader and payload
# ---------------------------------------------------------------------------
add_library(clarity_core STATIC
    client/core/version.cpp
    client/core/crypto.cpp
    client/core/config.cpp
    client/core/colour.cpp
    client/core/keycodes.cpp
    client/core/hwid.cpp
    client/core/model_crypto.cpp
    client/core/timing.cpp
    client/core/streamproof.cpp
    client/core/dxgi.cpp
)
target_include_directories(clarity_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/client")
target_link_libraries(clarity_core PUBLIC
    clarity_flags
    unofficial-sodium::sodium
    nlohmann_json::nlohmann_json
    bcrypt)
target_compile_definitions(clarity_core PUBLIC
    CLARITY_VERSION="${PROJECT_VERSION}"
    CLARITY_VERSION_MAJOR=${PROJECT_VERSION_MAJOR}
    CLARITY_VERSION_MINOR=${PROJECT_VERSION_MINOR}
    CLARITY_VERSION_PATCH=${PROJECT_VERSION_PATCH})

# ---------------------------------------------------------------------------
# engine - the payload's logic, as a static lib so tests can link it directly
# (the DLL stays a thin wrapper; see docs/DECISIONS.md D6)
# ---------------------------------------------------------------------------
add_library(clarity_engine STATIC
    client/payload/aim/response.cpp
    client/payload/aim/autofire.cpp
    client/payload/detect/postprocess.cpp
    client/payload/detect/track.cpp
    client/payload/capture/capture.cpp
    client/payload/capture/dxgi.cpp
    client/payload/capture/gdi.cpp
    client/payload/capture/worker.cpp
    client/payload/input/sendinput.cpp
    client/payload/input/serial.cpp
    client/payload/input/udp_vpad.cpp
    client/payload/input/usb_hid.cpp
    client/payload/input/rawhid.cpp
    client/payload/input/factory.cpp
    client/payload/inference/preprocess.cpp
    client/payload/inference/session.cpp
    client/payload/aim/curve.cpp
    client/payload/runtime/runtime.cpp
    client/payload/render/annotate.cpp
)
target_include_directories(clarity_engine PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/client")
target_link_libraries(clarity_engine PUBLIC clarity_core)

# --- GPU inference runtime (pinned by tools/fetch-deps.ps1; D7 tier-1) ----------
# ORT is not in vcpkg: the vcpkg build has no DirectML execution provider, and the version
# here is pinned to the oracle's python wheel so inference parity means something (D14).
set(CLARITY_ORT_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/onnxruntime")
if(EXISTS "${CLARITY_ORT_DIR}/include/onnxruntime_cxx_api.h")
    # imported target: carries its own absolute location, so dependents of the static
    # engine resolve it without a directory search path
    add_library(ort_runtime STATIC IMPORTED GLOBAL)
    set_target_properties(ort_runtime PROPERTIES
        IMPORTED_LOCATION "${CLARITY_ORT_DIR}/bin/onnxruntime.lib"
        INTERFACE_INCLUDE_DIRECTORIES "${CLARITY_ORT_DIR}/include")
    target_link_libraries(clarity_engine PUBLIC ort_runtime)

    # the DLLs are staged next to the binaries once both targets exist (see below)
    file(GLOB CLARITY_ORT_DLLS "${CLARITY_ORT_DIR}/bin/*.dll")
else()
    message(WARNING "onnxruntime not fetched - run tools/fetch-deps.ps1 -Only ort")
endif()
# platform libs for the capture backends (docs/PLAN.md C2)
target_link_libraries(clarity_engine PUBLIC d3d11 dxgi winmm ws2_32 iphlpapi hid setupapi)

# ---------------------------------------------------------------------------
# payload - the engine, loaded from memory by the loader (docs/DECISIONS.md D6)
# ---------------------------------------------------------------------------
add_library(clarity_payload SHARED
    client/payload/dllmain.cpp
)
target_include_directories(clarity_payload PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/client")
target_link_libraries(clarity_payload PUBLIC clarity_engine)
set_target_properties(clarity_payload PROPERTIES
    PREFIX ""                 # payload.dll, not libpayload.dll
    OUTPUT_NAME "payload")

# ---------------------------------------------------------------------------
# loader - small native exe: login, heartbeat, dependency fetch, PE loader
# ---------------------------------------------------------------------------
add_executable(clarity_loader WIN32
    client/loader/main.cpp
)
target_include_directories(clarity_loader PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/client")
target_link_libraries(clarity_loader PRIVATE clarity_core)
set_target_properties(clarity_loader PROPERTIES OUTPUT_NAME "Clarity")
if(MINGW)
    # onnxruntime_c_api.h defines ORT_API_CALL as `_stdcall`, which MinGW does not provide
    # (it only has __stdcall). Define it so include order cannot matter.
    target_compile_definitions(clarity_flags INTERFACE _stdcall=__stdcall)
    target_link_options(clarity_loader PRIVATE -municode)
    # the test executables are console apps; only the loader needs the unicode entry
endif()

if(CLARITY_ORT_DLLS)
    foreach(target clarity_loader clarity_payload)
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different ${CLARITY_ORT_DLLS}
                    "$<TARGET_FILE_DIR:${target}>"
            COMMENT "copying onnxruntime/DirectML next to ${target}")
    endforeach()
endif()

# dependency cache root, available to both at compile time
target_compile_definitions(clarity_core PUBLIC
    CLARITY_DEPS_DIR_DEFAULT="${CLARITY_DEPS_DIR}")

# ---------------------------------------------------------------------------
# tests
# ---------------------------------------------------------------------------
if(CLARITY_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

# ---------------------------------------------------------------------------
# Summary
# ---------------------------------------------------------------------------
message(STATUS "-----------------------------------------------")
message(STATUS "Clarity V3 C++ ${PROJECT_VERSION}")
message(STATUS "  generator   : ${CMAKE_GENERATOR}")
message(STATUS "  build type  : ${CMAKE_BUILD_TYPE}")
message(STATUS "  tests       : ${CLARITY_BUILD_TESTS}")
message(STATUS "  oracle      : ${CMAKE_CURRENT_SOURCE_DIR}/oracle (submodule)")
message(STATUS "-----------------------------------------------")

# ---------------------------------------------------------------------------
# gui - Qt6 menu (C5). Not part of the payload yet: it is a development host
# until the loader/payload wiring at C7.
# ---------------------------------------------------------------------------
set(CLARITY_QT_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/Qt/6.8.3/msvc2022_64")
if(EXISTS "${CLARITY_QT_DIR}/lib/cmake/Qt6/Qt6Config.cmake")
    list(APPEND CMAKE_PREFIX_PATH "${CLARITY_QT_DIR}")
    find_package(Qt6 COMPONENTS Widgets Svg REQUIRED)

    add_executable(clarity_gui WIN32
        client/gui/main.cpp
        client/gui/theme.cpp
        client/gui/widgets.cpp
        client/gui/widgets.h
    )
    set_target_properties(clarity_gui PROPERTIES AUTOMOC ON)
    target_include_directories(clarity_gui PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/client")
    target_link_libraries(clarity_gui PRIVATE clarity_core Qt6::Widgets Qt6::Svg)

    # the runtime DLLs and the Qt plugins both have to be next to the binary
    add_custom_command(TARGET clarity_gui POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${CLARITY_ORT_DLLS}
                "$<TARGET_FILE_DIR:clarity_gui>"
        COMMAND ${CMAKE_COMMAND} -E copy_directory
                "${CLARITY_QT_DIR}/bin" "$<TARGET_FILE_DIR:clarity_gui>"
        COMMAND ${CMAKE_COMMAND} -E copy_directory
                "${CLARITY_QT_DIR}/plugins/platforms" "$<TARGET_FILE_DIR:clarity_gui>/platforms"
        COMMAND ${CMAKE_COMMAND} -E copy_directory
                "${CLARITY_QT_DIR}/plugins/imageformats" "$<TARGET_FILE_DIR:clarity_gui>/imageformats"
        COMMENT "staging Qt plugins and runtime for clarity_gui")

    if(CLARITY_BUILD_TESTS)
        add_test(NAME gui_selftest COMMAND clarity_gui --selftest)
        set_tests_properties(gui_selftest PROPERTIES
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
    endif()
else()
    message(WARNING "Qt6 not fetched - run tools/fetch-deps.ps1 -Only qt")
endif()
