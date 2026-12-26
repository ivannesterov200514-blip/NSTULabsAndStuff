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
    add_executable(test_web_units tests/test_units.cpp)
    target_link_libraries(test_web_units PRIVATE web_api_lib)
    add_test(NAME web_units COMMAND test_web_units)
    set_tests_properties(web_units PROPERTIES TIMEOUT 30)

    find_package(Python3 REQUIRED COMPONENTS Interpreter)

    set(PR2_SERVER "${CMAKE_CURRENT_SOURCE_DIR}/../pr2/build/server_app" CACHE FILEPATH "Path to practice 2 TCP server")

    add_test(NAME openapi_contract
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_contract.py")
    set_tests_properties(openapi_contract PROPERTIES TIMEOUT 30)

    add_test(NAME web_integration_real
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_integration.py"
        --web "$<TARGET_FILE:web_api>" --tcp "${PR2_SERVER}" --suite real)
    set_tests_properties(web_integration_real PROPERTIES TIMEOUT 240)

    add_test(NAME web_integration_faults
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_integration.py"
        --web "$<TARGET_FILE:web_api>" --suite fake)
    set_tests_properties(web_integration_faults PROPERTIES TIMEOUT 180)
endif()
