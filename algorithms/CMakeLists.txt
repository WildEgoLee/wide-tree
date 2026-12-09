# Optional source-only modules: no links to the default tree target.
add_library(widetree_dense_index INTERFACE)
add_library(wide-tree::dense_index ALIAS widetree_dense_index)
target_compile_features(widetree_dense_index INTERFACE cxx_std_20)
target_include_directories(widetree_dense_index SYSTEM INTERFACE
  "${CMAKE_CURRENT_SOURCE_DIR}/vendor/unordered_dense/include"
)

add_library(widetree_flatbush INTERFACE)
add_library(wide-tree::flatbush ALIAS widetree_flatbush)
target_compile_features(widetree_flatbush INTERFACE cxx_std_20)
target_include_directories(widetree_flatbush SYSTEM INTERFACE
  "${CMAKE_CURRENT_SOURCE_DIR}/vendor/flatbush/include"
)

add_library(widetree_sorted_delta INTERFACE)
add_library(wide-tree::sorted_delta ALIAS widetree_sorted_delta)
target_compile_features(widetree_sorted_delta INTERFACE cxx_std_20)
target_include_directories(widetree_sorted_delta INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/include")

if(WIDE_TREE_BUILD_TESTS)
  add_executable(widetree_algorithms_tests ../tests/algorithms/test_algorithms.cpp)
  target_link_libraries(widetree_algorithms_tests PRIVATE
    wide-tree::dense_index wide-tree::flatbush wide-tree::sorted_delta
  )
  add_test(NAME wide-tree.algorithms COMMAND widetree_algorithms_tests)
endif()

if(WIDE_TREE_BUILD_BENCHMARKS)
  add_executable(widetree_dense_index_probe ../bench/algorithms/dense_index_probe.cpp)
  target_link_libraries(widetree_dense_index_probe PRIVATE wide-tree::dense_index)
endif()
