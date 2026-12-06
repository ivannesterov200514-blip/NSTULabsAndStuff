cmake_minimum_required(VERSION 3.16)

project(TaskManagerProtocol LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(FetchContent)
FetchContent_Declare(
    googletest
    URL https://github.com/google/googletest/archive/refs/tags/v1.18.0.zip
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
FetchContent_MakeAvailable(googletest)

enable_testing()
include(GoogleTest)

add_library(codec_lib
    codec/codec.cpp
    codec/commands.cpp
)

target_include_directories(codec_lib PUBLIC codec)

add_executable(test_codec tests/tests_codec.cpp)

target_link_libraries(test_codec PRIVATE codec_lib GTest::gtest_main)
gtest_discover_tests(test_codec)

find_package(Threads REQUIRED)
find_package(nlohmann_json QUIET)

if (NOT nlohmann_json_FOUND)
    FetchContent_Declare(
        nlohmann_json
        URL https://github.com/nlohmann/json/releases/download/v3.12.0/json.tar.xz
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    )
    FetchContent_MakeAvailable(nlohmann_json)
endif()

add_library(task_core
    core/src/dinarray.cpp
    core/src/table.cpp
    core/src/heap.cpp
    core/src/taskmanager.cpp
)

target_include_directories(task_core PUBLIC core/src)
target_link_libraries(task_core PUBLIC nlohmann_json::nlohmann_json)

add_executable(server_app
    server/server.cpp
    server/server_client.cpp
    server/server_network.cpp
    server/server_commands.cpp
    server/server_utils.cpp
)

target_include_directories(server_app PRIVATE server)
target_link_libraries(server_app PRIVATE task_core codec_lib Threads::Threads)

add_executable(client_app
    client/client.cpp
    client/client_network.cpp
    client/client_commands.cpp
)

target_include_directories(client_app PRIVATE client)
target_link_libraries(client_app PRIVATE codec_lib)
