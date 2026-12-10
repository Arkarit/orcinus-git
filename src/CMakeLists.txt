# SPDX-FileCopyrightText: 2026 Orcinus contributors
#
# SPDX-License-Identifier: GPL-2.0-or-later

# Everything but the plugin entry point, so the tests can use it directly.
add_library(orcinusgitcore STATIC
    gitstatus.cpp
    gitrepository.cpp
    gitplugin.cpp
    commitdialog.cpp
)
set_target_properties(orcinusgitcore PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(orcinusgitcore PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(orcinusgitcore PUBLIC
    Orcinus::DolphinVcs
    Qt6::Widgets
    KF6::CoreAddons
    KF6::I18n
    KF6::KIOCore
)

# Installed into orcinus/vcs: Orcinus loads it before Dolphin's plugins, Dolphin never does.
kcoreaddons_add_plugin(orcinus_git SOURCES gitpluginfactory.cpp INSTALL_NAMESPACE "orcinus/vcs")
target_link_libraries(orcinus_git PRIVATE orcinusgitcore)
