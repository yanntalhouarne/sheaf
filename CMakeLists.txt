cmake_minimum_required(VERSION 3.21)
project(sheaf LANGUAGES CXX)

# C++20 matches libqpdf's pkg-config requirements and gives defaulted comparisons.
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

find_package(Qt6 REQUIRED COMPONENTS Core Gui Network Qml Quick QuickControls2 DBus Test)
find_package(PkgConfig REQUIRED)
pkg_check_modules(POPPLER REQUIRED IMPORTED_TARGET poppler-qt6)
pkg_check_modules(QPDF REQUIRED IMPORTED_TARGET libqpdf)

# Everything but main.cpp, shared by the app and the tests, so each source
# compiles once and a new file in src/ needs no line here.
file(GLOB sheaf_sources CONFIGURE_DEPENDS src/*.cpp src/*.h)
list(REMOVE_ITEM sheaf_sources ${CMAKE_SOURCE_DIR}/src/main.cpp)
add_library(sheaf_core STATIC ${sheaf_sources})
target_include_directories(sheaf_core PUBLIC src)
target_link_libraries(sheaf_core PUBLIC
  Qt6::Core Qt6::Gui Qt6::Network Qt6::Qml Qt6::Quick Qt6::QuickControls2 Qt6::DBus
  PkgConfig::POPPLER PkgConfig::QPDF)
target_compile_options(sheaf_core PUBLIC -Wall -Wextra)

add_executable(sheaf src/main.cpp src/resources.qrc)
target_link_libraries(sheaf PRIVATE sheaf_core)

# The tests load the real Main.qml, so they carry the resources too.
enable_testing()
add_executable(sheaf_tests tests/sheaf_tests.cpp src/resources.qrc)
target_link_libraries(sheaf_tests PRIVATE sheaf_core Qt6::Test)
add_test(NAME sheaf_tests COMMAND sheaf_tests)
set_tests_properties(sheaf_tests PROPERTIES ENVIRONMENT QT_QPA_PLATFORM=offscreen)

# The command line is tested as an agent uses it: the built binary, no display.
if(EXISTS ${CMAKE_SOURCE_DIR}/tests/test_cli.py)
  add_test(NAME cli_tests
    COMMAND python3 -B -m unittest discover -s ${CMAKE_SOURCE_DIR}/tests -p "test_*.py")
  set_tests_properties(cli_tests PROPERTIES ENVIRONMENT SHEAF=$<TARGET_FILE:sheaf>)
endif()

# `cmake --install build --prefix ~/.local` puts the app in the launcher
# before it is packaged; a package installs the same files under /usr.
include(GNUInstallDirs)
install(TARGETS sheaf RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES share/sheaf.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES share/sheaf.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
install(FILES LICENSE DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/sheaf)
