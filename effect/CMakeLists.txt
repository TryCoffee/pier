# SPDX-License-Identifier: GPL-3.0-or-later
# Pier True Glass: the KWin effect behind the dock's "True Glass" shelf style. A separate plugin,
# loaded by KWin (not by Pier); it only ever draws behind the window of a process that asks for it.
find_package(KWin REQUIRED)
find_package(Qt6 REQUIRED COMPONENTS DBus)

add_library(pier_trueglass MODULE main.cpp trueglass.cpp)
qt_add_resources(pier_trueglass pier_trueglass_shaders
    PREFIX "/effects/pier_trueglass"
    FILES shaders/vertex.vert shaders/downsample.frag shaders/upsample.frag shaders/glass.frag)
target_link_libraries(pier_trueglass PRIVATE KWin::kwin Qt6::DBus)
target_compile_features(pier_trueglass PRIVATE cxx_std_23)
set_target_properties(pier_trueglass PROPERTIES PREFIX "")   # KWin plugins have no lib prefix

# KWin looks in Qt's plugin path: with a ~/.local prefix this needs QT_PLUGIN_PATH (see README)
# (a component of its own: the packages ship it separately, rebuilt for every KWin release)
install(TARGETS pier_trueglass DESTINATION ${CMAKE_INSTALL_LIBDIR}/qt6/plugins/kwin/effects/plugins COMPONENT trueglass)
