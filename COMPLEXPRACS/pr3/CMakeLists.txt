
cmake_minimum_required(VERSION 3.16)

project(TaskManagerWebAPI LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(FetchContent)

FetchContent_Declare(
    httplib
    GIT_REPOSITORY https://github.com/yhirose/cpp-httplib.git
    GIT_TAG v0.18.3
)

FetchContent_Declare(
    nlohmann_json
    GIT_REPOSITORY https://github.com/nlohmann/json.git
    GIT_TAG v3.11.3
)

FetchContent_MakeAvailable(httplib nlohmann_json)

find_package(Threads REQUIRED)

add_library(web_api_lib STATIC
    api/api.cpp
    auth/auth.cpp
    backend/backend.cpp
    pool/pool.cpp
    mapping/mapping.cpp
    config/config.cpp
    logs/logg.cpp
    ../pr2/codec/codec.cpp
    ../pr2/codec/commands.cpp
)

target_include_directories(web_api_lib PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/../pr2/codec
)

target_link_libraries(web_api_lib PUBLIC
    httplib::httplib
    nlohmann_json::nlohmann_json
    Threads::Threads
)

target_compile_options(web_api_lib PRIVATE -Wall -Wextra -Wpedantic)

add_executable(web_api main.cpp)
target_link_libraries(web_api PRIVATE web_api_lib)
target_compile_options(web_api PRIVATE -Wall -Wextra -Wpedantic)

include(CTest)

if(BUILD_TESTING)
    find_package(GTest QUIET)
    if(NOT TARGET GTest::gtest_main)
        FetchContent_Declare(
            googletest
            GIT_REPOSITORY https://github.com/google/googletest.git
            GIT_TAG v1.15.2
        )
        FetchContent_MakeAvailable(googletest)
    endif()

    find_package(yaml-cpp 0.9 QUIET CONFIG)
    if(NOT TARGET yaml-cpp::yaml-cpp)
        set(YAML_CPP_BUILD_TESTS OFF CACHE BOOL "Build yaml-cpp self-tests")
        set(YAML_CPP_BUILD_TOOLS OFF CACHE BOOL "Build yaml-cpp tools")
        FetchContent_Declare(
            yaml-cpp
            GIT_REPOSITORY https://github.com/jbeder/yaml-cpp.git
            GIT_TAG yaml-cpp-0.9.0
        )
        FetchContent_MakeAvailable(yaml-cpp)
    endif()

    set(PR2_SERVER "${CMAKE_CURRENT_SOURCE_DIR}/../pr2/build/server_app" CACHE FILEPATH "Built practice 2 TCP server")

    add_executable(test_web_units tests/test_units.cpp)
    target_link_libraries(test_web_units PRIVATE web_api_lib GTest::gtest_main)
    add_test(NAME web_units COMMAND test_web_units)
    set_tests_properties(web_units PROPERTIES TIMEOUT 30)

    add_library(test_openapi_support STATIC tests/openapi_contract.cpp)
    target_link_libraries(test_openapi_support PUBLIC httplib::httplib nlohmann_json::nlohmann_json yaml-cpp::yaml-cpp)
    target_compile_definitions(test_openapi_support PRIVATE OPENAPI_PATH="${CMAKE_CURRENT_SOURCE_DIR}/openapi.yaml")

    add_executable(test_web_contract tests/test_contract.cpp)
    target_link_libraries(test_web_contract PRIVATE test_openapi_support GTest::gtest_main)
    add_test(NAME openapi_contract COMMAND test_web_contract)
    set_tests_properties(openapi_contract PROPERTIES TIMEOUT 30)

    add_executable(test_web_integration
        tests/test_integration.cpp
        tests/test_process.cpp
        tests/fake_backend.cpp
    )
    target_link_libraries(test_web_integration PRIVATE test_openapi_support GTest::gtest_main Threads::Threads)
    target_compile_definitions(test_web_integration PRIVATE
        WEB_API_BIN="$<TARGET_FILE:web_api>"
        PR2_SERVER_BIN="${PR2_SERVER}"
    )
    add_dependencies(test_web_integration web_api)

    add_test(NAME web_integration_real COMMAND test_web_integration --gtest_filter=RealTests.*)
    add_test(NAME web_integration_faults COMMAND test_web_integration --gtest_filter=FaultTests.*)
    set_tests_properties(web_integration_real web_integration_faults PROPERTIES TIMEOUT 240)
endif()
