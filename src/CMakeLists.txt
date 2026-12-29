# SPDX-FileCopyrightText: 2026 Orcinus contributors
#
# SPDX-License-Identifier: GPL-2.0-or-later

# Everything but the plugin entry point, so the tests can use it directly.
add_library(orcinusgitcore STATIC
    gitaitools.cpp
    gitstatus.cpp
    gitrepository.cpp
    gitjob.cpp
    gitoperations.cpp
    giterrordialog.cpp
    gitplugin.cpp
    gitwindowextension.cpp
    gitwindowplugin.cpp
    gitsettings.cpp
    gitsettingspages.cpp
    branchmenu.cpp
    commitdialog.cpp
    commitdraft.cpp
    commitwidgets.cpp
    diffhighlighter.cpp
    gitpanel.cpp
    gitpush.cpp
    panelsection.cpp
    newfileactions.cpp
    lfsactions.cpp
    lfslocks.cpp
    lfslockswindow.cpp
    gitfilemodel.cpp
    gitfilelist.cpp
    diffviewer.cpp
    repositorymonitor.cpp
    commitlist.cpp
    workingtreewindow.cpp
    revertdialog.cpp
    changeactions.cpp
    stashdialog.cpp
    stashmenu.cpp
    stashwindow.cpp
    mergedialog.cpp
    refdialogs.cpp
    logwindow.cpp
)
set_target_properties(orcinusgitcore PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(orcinusgitcore PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
# The plugin API is a preview (0.N): say that we know.
target_compile_definitions(orcinusgitcore PUBLIC ORCINUS_PLUGIN_API_UNSTABLE)
target_link_libraries(orcinusgitcore PUBLIC
    Orcinus::DolphinVcs
    Orcinus::Plugins
    Qt6::Concurrent
    Qt6::Widgets
    KF6::ColorScheme
    KF6::CoreAddons
    KF6::I18n
    KF6::KIOCore
    KF6::KIOGui
    KF6::ConfigCore
    KF6::WidgetsAddons
)

# The metadata names the API version the plugin is built against.
configure_file(orcinus_git.json.in ${CMAKE_CURRENT_BINARY_DIR}/orcinus_git.json @ONLY)

# Orcinus uses it before Dolphin's version control plugins; Dolphin never loads it.
kcoreaddons_add_plugin(orcinus_git SOURCES gitpluginfactory.cpp INSTALL_NAMESPACE "${ORCINUS_PLUGIN_NAMESPACE}")
target_include_directories(orcinus_git PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
# Embed the metadata again when it changes, e.g. for another API version. AUTOMOC does not see
# this dependency by itself, and the object file needs it to be compiled in the same build.
set_property(TARGET orcinus_git APPEND PROPERTY AUTOMOC_DEPEND_FILTERS
    "K_PLUGIN_FACTORY_WITH_JSON" "K_PLUGIN_FACTORY_WITH_JSON[(][^,]*, *\"([^\"]+)\"")
set_property(SOURCE gitpluginfactory.cpp APPEND PROPERTY OBJECT_DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/orcinus_git.json)
target_link_libraries(orcinus_git PRIVATE orcinusgitcore)
