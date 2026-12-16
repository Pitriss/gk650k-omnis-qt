cmake_minimum_required(VERSION 3.21)
project(gk650k_vu_poc VERSION 0.5.10 LANGUAGES C CXX)
set(CMAKE_AUTORCC OFF)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
include(GNUInstallDirs)
find_package(Threads REQUIRED)
find_package(PkgConfig REQUIRED)
if(NOT TARGET PkgConfig::HIDAPI)
    pkg_check_modules(HIDAPI REQUIRED IMPORTED_TARGET hidapi-hidraw)
endif()
pkg_check_modules(PULSE REQUIRED IMPORTED_TARGET libpulse-simple)
add_executable(gk650k-vu-poc
    src/main.cpp
    src/DaemonMode.cpp
    src/SessionState.cpp
    src/VuRenderer.cpp
    src/vu.c
    src/EvisionProtocol.cpp
    src/EvisionInputFix.cpp
    src/KeyboardReader.cpp
    src/TransientRgbPreview.cpp)
target_include_directories(gk650k-vu-poc PRIVATE src)
target_link_libraries(gk650k-vu-poc PRIVATE PkgConfig::HIDAPI PkgConfig::PULSE Threads::Threads)
target_compile_options(gk650k-vu-poc PRIVATE -Wall -Wextra -Wpedantic)

install(TARGETS gk650k-vu-poc RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

if(PROJECT_IS_TOP_LEVEL)
    include(CTest)
endif()
if(BUILD_TESTING)
    add_test(NAME vu-poc-help COMMAND gk650k-vu-poc --help)
    set_tests_properties(vu-poc-help PROPERTIES PASS_REGULAR_EXPRESSION "--hybrid")
    add_executable(evision-input-test tests/evision_input_test.cpp src/EvisionInputFix.cpp)
    target_include_directories(evision-input-test PRIVATE src)
    target_compile_options(evision-input-test PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME evision-input COMMAND evision-input-test)
    add_executable(session-state-test tests/session_state_test.cpp src/SessionState.cpp)
    target_include_directories(session-state-test PRIVATE src)
    target_link_libraries(session-state-test PRIVATE Threads::Threads)
    target_compile_options(session-state-test PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME session-state COMMAND session-state-test)
    add_executable(vu-renderer-test tests/vu_renderer_test.cpp src/VuRenderer.cpp)
    target_include_directories(vu-renderer-test PRIVATE src)
    target_compile_options(vu-renderer-test PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME vu-renderer COMMAND vu-renderer-test)
endif()
