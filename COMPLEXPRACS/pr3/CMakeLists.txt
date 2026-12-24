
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

add_executable(web_api
    main.cpp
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

target_include_directories(web_api PRIVATE
    ../pr2/codec
)

target_link_libraries(web_api PRIVATE
    httplib::httplib
    nlohmann_json::nlohmann_json
    Threads::Threads
)

target_compile_options(web_api PRIVATE
    -Wall
    -Wextra
    -Wpedantic
)