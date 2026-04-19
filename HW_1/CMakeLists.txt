find_package(nlohmann_json 3.2.0 REQUIRED)
find_package(Threads REQUIRED)

set(HW1_INC ${CMAKE_CURRENT_SOURCE_DIR}/include)

add_executable(hw1_standard standard/main.cpp)
target_include_directories(hw1_standard PRIVATE ${HW1_INC})
target_link_libraries(hw1_standard PRIVATE
    back-tester-common
    nlohmann_json::nlohmann_json
)

add_executable(hw1_hard hard/main.cpp)
target_include_directories(hw1_hard PRIVATE ${HW1_INC})
target_link_libraries(hw1_hard PRIVATE
    back-tester-common
    nlohmann_json::nlohmann_json
    Threads::Threads
)
