cmake_minimum_required(VERSION 3.16)
project(InsightPilot_CPP LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
include(FetchContent)

# Crow
FetchContent_Declare(crow GIT_REPOSITORY https://github.com/CrowCpp/Crow.git GIT_TAG v1.2+1)
FetchContent_MakeAvailable(crow)

# cpr
set(CPR_BUILD_TESTS OFF)
set(CPR_BUILD_TESTS_SSL OFF)
FetchContent_Declare(cpr GIT_REPOSITORY https://github.com/libcpr/cpr.git GIT_TAG 1.10.5)
FetchContent_MakeAvailable(cpr)

# nlohmann/json
FetchContent_Declare(nlohmann_json GIT_REPOSITORY https://github.com/nlohmann/json.git GIT_TAG v3.11.3)
FetchContent_MakeAvailable(nlohmann_json)

find_package(SQLite3 REQUIRED)

add_executable(InsightPilot_CPP main.cpp)
target_link_libraries(InsightPilot_CPP PRIVATE crow::crow cpr::cpr SQLite::SQLite3 nlohmann_json::nlohmann_json)
if(UNIX) target_link_libraries(InsightPilot_CPP PRIVATE pthread) endif()
