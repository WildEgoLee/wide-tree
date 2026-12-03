cmake_minimum_required(VERSION 3.22)
project(wide_tree_consumer LANGUAGES CXX)

if(DEFINED WIDE_TREE_SOURCE_DIR)
  # FetchContent can write SOURCE_DIR into a generated CMake script.
  file(TO_CMAKE_PATH "${WIDE_TREE_SOURCE_DIR}" WIDE_TREE_SOURCE_DIR)
endif()

if(WIDE_TREE_CONSUMER_MODE STREQUAL "subdirectory")
  add_subdirectory("${WIDE_TREE_SOURCE_DIR}" wide-tree)
elseif(WIDE_TREE_CONSUMER_MODE STREQUAL "fetch")
  include(FetchContent)
  FetchContent_Declare(wide-tree SOURCE_DIR "${WIDE_TREE_SOURCE_DIR}")
  FetchContent_MakeAvailable(wide-tree)
elseif(WIDE_TREE_CONSUMER_MODE STREQUAL "package")
  find_package(wide-tree 1.0 CONFIG REQUIRED)
else()
  message(FATAL_ERROR "Select subdirectory, fetch, or package with WIDE_TREE_CONSUMER_MODE")
endif()

enable_testing()
add_executable(wide_tree_consumer main.cpp)
target_link_libraries(wide_tree_consumer PRIVATE wide-tree::wide-tree)
add_test(NAME wide-tree.consumer COMMAND wide_tree_consumer)

if(WIN32)
  # A DLL from the dependency build or install prefix can live beside a different executable.
  set_tests_properties(wide-tree.consumer PROPERTIES
    ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:wide-tree::wide-tree>"
  )
endif()
