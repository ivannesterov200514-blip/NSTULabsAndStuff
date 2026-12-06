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

add_executable(test_codec
    tests/tests_codec.cpp
)

target_link_libraries(test_codec PRIVATE codec_lib GTest::gtest_main)
gtest_discover_tests(test_codec)

add_executable(client_app
    client/client.cpp
    client/client_network.cpp
    client/client_commands.cpp
)

target_include_directories(client_app PRIVATE client)
target_link_libraries(client_app PRIVATE codec_lib)
