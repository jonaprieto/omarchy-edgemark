cmake_minimum_required(VERSION 3.21)
project(edgemark LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

find_package(Qt6 REQUIRED COMPONENTS Core Gui Network Qml Quick QuickControls2 DBus WebEngineCore Test)
find_package(LayerShellQt REQUIRED)

# Everything but main.cpp, shared by the app and the tests, so each source
# compiles once and a new file in src/ needs no line here.
file(GLOB edgemark_sources CONFIGURE_DEPENDS src/*.cpp src/*.h)
list(REMOVE_ITEM edgemark_sources ${CMAKE_SOURCE_DIR}/src/main.cpp)
add_library(edgemark_core STATIC ${edgemark_sources})
target_include_directories(edgemark_core PUBLIC src)
target_link_libraries(edgemark_core PUBLIC
  Qt6::Core Qt6::Gui Qt6::Network Qt6::Qml Qt6::Quick Qt6::QuickControls2 Qt6::DBus)
find_package(PkgConfig REQUIRED)
pkg_check_modules(Sodium REQUIRED IMPORTED_TARGET libsodium)
pkg_check_modules(Hunspell REQUIRED IMPORTED_TARGET hunspell)
target_link_libraries(edgemark_core PUBLIC PkgConfig::Sodium PkgConfig::Hunspell LayerShellQt::Interface)
target_compile_options(edgemark_core PUBLIC -Wall -Wextra)

add_executable(edgemark src/main.cpp src/resources.qrc)
target_link_libraries(edgemark PRIVATE edgemark_core)

add_executable(edgemark-render render/main.cpp render/render.qrc)
target_link_libraries(edgemark-render PRIVATE Qt6::Gui Qt6::WebEngineCore)
target_compile_options(edgemark-render PRIVATE -Wall -Wextra)

# The tests load the real Main.qml, so they carry the resources too.
enable_testing()
add_executable(edgemark_tests tests/edgemark_tests.cpp src/resources.qrc)
target_link_libraries(edgemark_tests PRIVATE edgemark_core Qt6::Test)
add_test(NAME edgemark_tests COMMAND edgemark_tests)
set_tests_properties(edgemark_tests PROPERTIES ENVIRONMENT QT_QPA_PLATFORM=offscreen)

foreach(name storage vault sync age tools store markdown renderer window)
  add_executable(${name}_tests tests/${name}_tests.cpp src/resources.qrc)
  target_link_libraries(${name}_tests PRIVATE edgemark_core Qt6::Test)
  add_test(NAME ${name}_tests COMMAND ${name}_tests)
  set_tests_properties(${name}_tests PROPERTIES ENVIRONMENT QT_QPA_PLATFORM=offscreen)
endforeach()

add_test(NAME cli_tests COMMAND python3 ${CMAKE_SOURCE_DIR}/tests/cli_tests.py $<TARGET_FILE:edgemark>)

# `cmake --install build --prefix ~/.local` puts the app in the launcher
# before it is packaged; a package installs the same files under /usr.
include(GNUInstallDirs)
install(TARGETS edgemark RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(TARGETS edgemark-render RUNTIME DESTINATION lib/edgemark)
install(FILES share/edgemark.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
set(plugin_dir ${CMAKE_INSTALL_DATADIR}/edgemark/omarchy-plugin/jonaprieto.edgemark)
install(FILES BarWidget.qml manifest.json DESTINATION ${plugin_dir})
install(DIRECTORY i18n DESTINATION ${plugin_dir})
install(FILES share/edgemark.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
install(FILES LICENSE DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/edgemark)
