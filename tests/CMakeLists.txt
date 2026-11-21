# SPDX-License-Identifier: BSD-3-Clause
add_executable(test_core unit/test_core.cpp)
target_link_libraries(test_core PRIVATE cad2dagmc::core cad2dagmc_warnings)

if(Catch2_FOUND)
  target_link_libraries(test_core PRIVATE Catch2::Catch2WithMain)
  target_compile_definitions(test_core PRIVATE CAD2DAGMC_USE_CATCH2=1)
endif()

add_test(NAME core_tests COMMAND test_core)
