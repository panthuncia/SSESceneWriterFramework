set(SWF_TEST_BIN "${CMAKE_BINARY_DIR}/tests/bin")

add_executable(swf_abi_layout abi_layout.cpp)
target_include_directories(swf_abi_layout PRIVATE "${SWF_ROOT}/include")
add_test(NAME abi_layout COMMAND swf_abi_layout)

# Hosts embedding different SWF versions. b and c tie on version, d loads late. e and g have the next ABI major beside this one, g at
# b's version. f has only the next one.
set(hosts a b c d e f g)
set(host_versions 0.1.0.0 0.2.0.0 0.2.0.0 0.3.0.0 1.0.0.0 1.1.0.0 0.2.0.0)
foreach(host version IN ZIP_LISTS hosts host_versions)
	set(definitions SWF_TESTING)
	if(host MATCHES "^[eg]$")
		list(APPEND definitions SWF_TESTING_NEXT_MAJOR)
	elseif(host STREQUAL "f")
		list(APPEND definitions SWF_TESTING_NEXT_MAJOR_ALONE)
	endif()
	swf_embedded_library(swf_test_core_${host} VERSION ${version} DEFINITIONS ${definitions})
	add_library(swf_host_${host} SHARED election/TestHost.cpp)
	target_link_libraries(swf_host_${host} PRIVATE swf_test_core_${host})
	swf_internal_compile(swf_host_${host} VERSION ${version} DEFINITIONS ${definitions})
	set_target_properties(swf_host_${host} PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${SWF_TEST_BIN}")
	list(APPEND host_targets swf_host_${host})
endforeach()

# A client under another license: the C loader only, compiled as C.
add_library(swf_client_only SHARED election/TestClient.c)
target_link_libraries(swf_client_only PRIVATE swf_interface)
target_compile_definitions(swf_client_only PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
set_target_properties(swf_client_only PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${SWF_TEST_BIN}")

add_executable(swf_election_tests election/Runner.cpp)
target_link_libraries(swf_election_tests PRIVATE swf_interface)
target_compile_definitions(swf_election_tests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
set_target_properties(swf_election_tests PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${SWF_TEST_BIN}")
add_dependencies(swf_election_tests ${host_targets} swf_client_only)

set(scenarios order_abc order_cba fallback all_fail pin_host pin_version disabled
	unsupported_runtime late_candidate client_only old_provider_new_client new_provider_old_client
	dropped_major tie_by_abi dispatch scene_write cpp_api)
foreach(scenario IN LISTS scenarios)
	add_test(NAME election_${scenario} COMMAND swf_election_tests ${scenario}
		WORKING_DIRECTORY "${SWF_TEST_BIN}")
endforeach()

# Beside a copy of ABI major 1: a host DLL (tests/election/TestHost.cpp) from a build of commit e556e17.
set(SWF_V1_HOST "" CACHE FILEPATH "swf_host_a.dll of an ABI major 1 build, for the tests beside such a copy")
if(SWF_V1_HOST)
	add_custom_command(TARGET swf_election_tests POST_BUILD
		COMMAND ${CMAKE_COMMAND} -E copy_if_different "${SWF_V1_HOST}" "${SWF_TEST_BIN}/swf_host_v1.dll")
	foreach(scenario IN ITEMS v1_first v1_last v1_early v1_pinned_first v1_pinned_last v1_fallback)
		add_test(NAME election_${scenario} COMMAND swf_election_tests ${scenario}
			WORKING_DIRECTORY "${SWF_TEST_BIN}")
	endforeach()
endif()

# The store families' stubs, run against a synthetic image (links host a's core).
add_executable(swf_store_tests stores/StoreTests.cpp)
target_link_libraries(swf_store_tests PRIVATE swf_test_core_a xbyak::xbyak)
swf_internal_compile(swf_store_tests VERSION 0.1.0.0 DEFINITIONS SWF_TESTING)
add_test(NAME store_stubs COMMAND swf_store_tests)

# The dispatch without a subscriber limit: many subscribers, nested PRE/POST scratch.
add_executable(swf_dispatch_tests dispatch/DispatchTests.cpp)
target_link_libraries(swf_dispatch_tests PRIVATE swf_test_core_a)
swf_internal_compile(swf_dispatch_tests VERSION 0.1.0.0 DEFINITIONS SWF_TESTING)
add_test(NAME dispatch COMMAND swf_dispatch_tests)

# The always-render list's events around its writers, nested ones included.
add_executable(swf_always_render_tests always_render/AlwaysRenderTests.cpp)
target_link_libraries(swf_always_render_tests PRIVATE swf_test_core_a)
swf_internal_compile(swf_always_render_tests VERSION 0.1.0.0 DEFINITIONS SWF_TESTING)
add_test(NAME always_render COMMAND swf_always_render_tests)

# The detour families end to end: fake RTTI vtables, real detours, a synthetic call-site region.
add_executable(swf_detour_tests detours/DetourTests.cpp)
target_link_libraries(swf_detour_tests PRIVATE swf_test_core_a)
swf_internal_compile(swf_detour_tests VERSION 0.1.0.0 DEFINITIONS SWF_TESTING)
target_include_directories(swf_detour_tests PRIVATE ${DETOURS_INCLUDE_DIRS})
add_test(NAME detour_families COMMAND swf_detour_tests)

# Other plugins' hooks on SWF's targets, before and after SWF: Detours, hand-rolled prologue
# hooks, slot swaps and call-site rewrites all chain.
add_executable(swf_interop_tests interop/InteropTests.cpp)
target_link_libraries(swf_interop_tests PRIVATE swf_test_core_a)
swf_internal_compile(swf_interop_tests VERSION 0.1.0.0 DEFINITIONS SWF_TESTING)
target_include_directories(swf_interop_tests PRIVATE ${DETOURS_INCLUDE_DIRS})
add_test(NAME interop COMMAND swf_interop_tests)

# Every family's verify pass against a clean game executable (`swf_table_check <exe> <se|ae|ae17> <bin>`): a table checked without
# launching the game. Linked away from 0x140000000, where it maps the executable.
add_executable(swf_table_check tables/TableCheck.cpp)
target_link_libraries(swf_table_check PRIVATE swf_test_core_a)
swf_internal_compile(swf_table_check VERSION 0.1.0.0 DEFINITIONS SWF_TESTING)
target_link_options(swf_table_check PRIVATE /DYNAMICBASE /BASE:0x7FF600000000)
set_target_properties(swf_table_check PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${SWF_TEST_BIN}")

# The standalone plugin's version data under SKSE's rules, for each supported game version.
if(TARGET SceneWriterFramework)
	add_executable(swf_plugin_tests plugin/PluginTests.cpp)
	target_link_libraries(swf_plugin_tests PRIVATE swf_interface)
	target_compile_features(swf_plugin_tests PRIVATE cxx_std_20)
	target_compile_definitions(swf_plugin_tests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
	add_dependencies(swf_plugin_tests SceneWriterFramework)
	add_test(NAME plugin_versions COMMAND swf_plugin_tests $<TARGET_FILE:SceneWriterFramework>)
endif()

# An SKSE plugin that checks the elected provider in the game and logs PASS or FAIL (SWFGameClient.log). It uses the interface only.
add_library(swf_game_client SHARED game/GameClient.cpp)
target_link_libraries(swf_game_client PRIVATE swf_interface)
target_compile_definitions(swf_game_client PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
set_target_properties(swf_game_client PROPERTIES OUTPUT_NAME SWFGameClient RUNTIME_OUTPUT_DIRECTORY "${SWF_TEST_BIN}")
