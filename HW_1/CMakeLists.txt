cmake_minimum_required(VERSION 3.20)
project(HW1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(APPLE)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "10.15" CACHE STRING "Minimum macOS version")
endif()

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

# ─── nlohmann/json ───────────────────────────────────────────────────────────
# Option A (preferred, macOS with Homebrew):
#   brew install nlohmann-json
#   cmake will find it via find_package below.
#
# Option B (fallback – FetchContent from GitHub):
#   Uncomment the block below if find_package fails.
#
# include(FetchContent)
# FetchContent_Declare(nlohmann_json
#     URL https://github.com/nlohmann/json/releases/download/v3.11.3/json.tar.xz
# )
# FetchContent_MakeAvailable(nlohmann_json)

find_package(nlohmann_json 3.2.0 REQUIRED)

# ─── Shared include dir ──────────────────────────────────────────────────────
set(SHARED_INC ${CMAKE_SOURCE_DIR}/include)

# ─── Standard task ───────────────────────────────────────────────────────────
add_executable(standard standard/main.cpp)
target_include_directories(standard PRIVATE ${SHARED_INC})
target_link_libraries(standard PRIVATE nlohmann_json::nlohmann_json)
target_compile_options(standard PRIVATE -O2 -Wall -Wextra)

# ─── Hard task ───────────────────────────────────────────────────────────────
find_package(Threads REQUIRED)

add_executable(hard hard/main.cpp)
target_include_directories(hard PRIVATE ${SHARED_INC})
target_link_libraries(hard PRIVATE
    nlohmann_json::nlohmann_json
    Threads::Threads
)
target_compile_options(hard PRIVATE -O2 -Wall -Wextra)
