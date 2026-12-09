cmake_minimum_required(VERSION 3.22)
project(wide-tree VERSION 1.0.0 LANGUAGES CXX)

include(GNUInstallDirs)

option(WIDE_TREE_BUILD_TESTS "Build the wide-tree acceptance tests" ${PROJECT_IS_TOP_LEVEL})
option(WIDE_TREE_BUILD_ALGORITHMS "Expose optional collected algorithm targets" OFF)
option(WIDE_TREE_BUILD_BENCHMARKS "Build the wide-tree microbenchmark" OFF)
option(WIDE_TREE_BUILD_FILESYSTEM "Build the filesystem adapter" OFF)
option(WIDE_TREE_BUILD_QT "Build the Qt adapter and filesystem browser" OFF)
option(WIDE_TREE_INSTALL "Generate wide-tree install rules" ${PROJECT_IS_TOP_LEVEL})

add_library(wide-tree src/builder.cpp src/view.cpp)
add_library(wide-tree::wide-tree ALIAS wide-tree)
target_compile_features(wide-tree PUBLIC cxx_std_20)
target_include_directories(wide-tree PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
# The library exposes functions and has no public data symbols to import.
set_target_properties(wide-tree PROPERTIES WINDOWS_EXPORT_ALL_SYMBOLS ON)

if(WIDE_TREE_BUILD_TESTS)
  enable_testing()
  add_executable(widetree_tests tests/test_main.cpp)
  target_link_libraries(widetree_tests PRIVATE wide-tree::wide-tree)
  add_test(NAME wide-tree.core COMMAND widetree_tests)
endif()

if(WIDE_TREE_BUILD_BENCHMARKS)
  add_executable(widetree_bench bench/bench_main.cpp)
  target_link_libraries(widetree_bench PRIVATE wide-tree::wide-tree)
endif()

if(WIDE_TREE_BUILD_ALGORITHMS)
  add_subdirectory(algorithms)
endif()

if(WIDE_TREE_BUILD_FILESYSTEM OR WIDE_TREE_BUILD_QT)
  add_subdirectory(adapters)
endif()

if(WIDE_TREE_INSTALL)
  include(CMakePackageConfigHelpers)
  set(wide_tree_package_dir "${CMAKE_INSTALL_LIBDIR}/cmake/wide-tree")
  configure_package_config_file(
    cmake/wide-tree-config.cmake.in
    "${CMAKE_CURRENT_BINARY_DIR}/wide-tree-config.cmake"
    INSTALL_DESTINATION "${wide_tree_package_dir}"
  )
  write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/wide-tree-config-version.cmake"
    VERSION "${PROJECT_VERSION}"
    COMPATIBILITY SameMajorVersion
  )
  install(TARGETS wide-tree EXPORT wide-tree-targets
    ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}"
    LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}"
    RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}"
  )
  install(DIRECTORY include/widetree DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}")
  install(FILES LICENSE DESTINATION "${CMAKE_INSTALL_DATADIR}/wide-tree")
  install(EXPORT wide-tree-targets
    NAMESPACE wide-tree::
    DESTINATION "${wide_tree_package_dir}"
  )
  install(FILES
    "${CMAKE_CURRENT_BINARY_DIR}/wide-tree-config.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/wide-tree-config-version.cmake"
    DESTINATION "${wide_tree_package_dir}"
  )
endif()
