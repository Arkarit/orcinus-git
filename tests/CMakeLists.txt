# SPDX-FileCopyrightText: 2026 Orcinus contributors
#
# SPDX-License-Identifier: GPL-2.0-or-later

ecm_add_test(gitstatustest.cpp LINK_LIBRARIES orcinusgitcore Qt6::Test)

ecm_add_test(gitplugintest.cpp LINK_LIBRARIES orcinusgitcore Qt6::Test)
target_compile_definitions(gitplugintest PRIVATE ORCINUS_GIT_PLUGIN_FILE="$<TARGET_FILE:orcinus_git>")
add_dependencies(gitplugintest orcinus_git)
set_tests_properties(gitplugintest PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

ecm_add_test(gitoperationstest.cpp LINK_LIBRARIES orcinusgitcore Qt6::Test)

ecm_add_test(logtest.cpp LINK_LIBRARIES orcinusgitcore Qt6::Test)
set_tests_properties(logtest PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;LANGUAGE=en_US" TIMEOUT 180)

ecm_add_test(reftest.cpp LINK_LIBRARIES orcinusgitcore Qt6::Test)
set_tests_properties(reftest PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;LANGUAGE=en_US" TIMEOUT 120)

ecm_add_test(mergetest.cpp LINK_LIBRARIES orcinusgitcore Qt6::Test)
set_tests_properties(mergetest PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;LANGUAGE=en_US" TIMEOUT 120)

ecm_add_test(stashtest.cpp LINK_LIBRARIES orcinusgitcore Qt6::Test)
set_tests_properties(stashtest PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;LANGUAGE=en_US" TIMEOUT 120)

ecm_add_test(reverttest.cpp LINK_LIBRARIES orcinusgitcore Qt6::Test)
set_tests_properties(reverttest PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;LANGUAGE=en_US" TIMEOUT 120)
set_tests_properties(gitoperationstest PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;LANGUAGE=en_US" TIMEOUT 120)

ecm_add_tests(commitdialogtest.cpp gitaitoolstest.cpp gitpaneltest.cpp gitfilelisttest.cpp gitlfstest.cpp gitsettingstest.cpp workingtreewindowtest.cpp LINK_LIBRARIES orcinusgitcore Qt6::Test)
set_tests_properties(commitdialogtest gitaitoolstest gitpaneltest gitfilelisttest gitlfstest gitsettingstest workingtreewindowtest PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;LANGUAGE=en_US" TIMEOUT 120)
