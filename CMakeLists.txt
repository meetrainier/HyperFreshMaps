cmake_minimum_required(VERSION 3.24)
project(HyperFreshMaps VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
option(HFM_SANITIZERS "Enable AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
if(HFM_SANITIZERS)
    add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie)
    add_link_options(-fsanitize=address,undefined -no-pie)
endif()

find_package(GEOS 3.12 REQUIRED)
find_package(PROJ REQUIRED)
find_package(Protobuf REQUIRED)
find_package(nlohmann_json REQUIRED)
protobuf_generate_cpp(MVT_SOURCES MVT_HEADERS proto/vector_tile.proto)
add_library(hfm_mvt_schema STATIC ${MVT_SOURCES} ${MVT_HEADERS})
target_include_directories(hfm_mvt_schema PUBLIC "${CMAKE_CURRENT_BINARY_DIR}")
target_link_libraries(hfm_mvt_schema PUBLIC protobuf::libprotobuf)

function(hfm_warnings target)
    target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wshadow)
endfunction()

add_library(hfm_core STATIC
    cpp/src/projection.cpp cpp/src/ingest.cpp cpp/src/geometry.cpp
    cpp/src/compiler.cpp cpp/src/mvt.cpp cpp/src/inspect.cpp)
target_include_directories(hfm_core PUBLIC cpp/include)
target_link_libraries(hfm_core PUBLIC nlohmann_json::nlohmann_json
    PRIVATE GEOS::geos_c PROJ::proj hfm_mvt_schema)
hfm_warnings(hfm_core)

add_executable(hfm cpp/apps/hfm.cpp cpp/src/output.cpp)
target_link_libraries(hfm PRIVATE hfm_core)
set_target_properties(hfm PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
hfm_warnings(hfm)

include(CTest)
if(BUILD_TESTING)
    find_package(GTest REQUIRED)
    add_executable(hfm_unit tests/unit/core.cpp)
    target_link_libraries(hfm_unit PRIVATE hfm_core GTest::gtest_main)
    hfm_warnings(hfm_unit)
    include(GoogleTest)
    gtest_discover_tests(hfm_unit)
endif()
