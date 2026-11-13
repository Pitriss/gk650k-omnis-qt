cmake_minimum_required(VERSION 3.21)
project(gk650k_omnis_qt VERSION 0.9.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTORCC ON)

find_package(Qt6 6.2 REQUIRED COMPONENTS Widgets)
find_package(PkgConfig REQUIRED)
pkg_check_modules(HIDAPI REQUIRED IMPORTED_TARGET hidapi-hidraw)

add_library(gk650_protocol STATIC src/EvisionProtocol.cpp)
target_include_directories(gk650_protocol PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")

add_executable(gk650k-omnis-qt
    src/main.cpp
    data/default-keymap.qrc
    src/MainWindow.cpp
    src/MainWindowMapping.cpp
    src/AnsiKeyboardView.cpp
    src/KeyboardMapping.cpp
    src/TransientRgbPreview.cpp
    src/KeyboardReader.cpp
    src/KeyboardWriter.cpp
    src/RgbBankFile.cpp
    src/MainWindowBanks.cpp
    src/MainWindowEffects.cpp
)
target_link_libraries(gk650k-omnis-qt PRIVATE Qt6::Widgets PkgConfig::HIDAPI gk650_protocol)

add_executable(gk650k-omnis-dim src/DimMain.cpp src/KeyboardReader.cpp)
target_link_libraries(gk650k-omnis-dim PRIVATE PkgConfig::HIDAPI gk650_protocol)
install(TARGETS gk650k-omnis-dim RUNTIME DESTINATION bin)

include(CTest)
if(BUILD_TESTING)
    add_executable(gk650_protocol_tests tests/protocol_tests.cpp)
    target_link_libraries(gk650_protocol_tests PRIVATE gk650_protocol)
    add_test(NAME evision_protocol COMMAND gk650_protocol_tests)

    add_executable(gk650_tray_policy_tests tests/tray_policy_tests.cpp)
    target_include_directories(gk650_tray_policy_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    add_test(NAME tray_policy COMMAND gk650_tray_policy_tests)

    add_executable(gk650_keymap_tests tests/keymap_tests.cpp src/KeyboardMapping.cpp data/default-keymap.qrc)
    target_link_libraries(gk650_keymap_tests PRIVATE Qt6::Core)
    target_include_directories(gk650_keymap_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    add_test(NAME keyboard_mapping COMMAND gk650_keymap_tests)

    add_executable(gk650_rgb_bank_file_tests tests/rgb_bank_file_tests.cpp src/RgbBankFile.cpp)
    target_link_libraries(gk650_rgb_bank_file_tests PRIVATE Qt6::Core)
    target_include_directories(gk650_rgb_bank_file_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    add_test(NAME rgb_bank_file COMMAND gk650_rgb_bank_file_tests)

    add_executable(gk650_effect_modes_tests tests/effect_modes_tests.cpp)
    target_include_directories(gk650_effect_modes_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    add_test(NAME effect_modes COMMAND gk650_effect_modes_tests)

    add_executable(gk650_transient_rgb_tests tests/transient_rgb_tests.cpp)
    target_link_libraries(gk650_transient_rgb_tests PRIVATE gk650_protocol)
    add_test(NAME transient_rgb_protocol COMMAND gk650_transient_rgb_tests)
endif()
include(GNUInstallDirs)
install(TARGETS gk650k-omnis-qt RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES data/gk650k-omnis-qt.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
