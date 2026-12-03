add_library(wide-tree-filesystem STATIC filesystem/filesystem.cpp)
target_link_libraries(wide-tree-filesystem PUBLIC wide-tree::wide-tree)
target_include_directories(wide-tree-filesystem PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/filesystem")

if(WIDE_TREE_BUILD_TESTS OR WIDE_TREE_BUILD_QT)
  find_package(Threads REQUIRED)
endif()

if(WIDE_TREE_BUILD_TESTS)
  add_executable(widetree_filesystem_test ../tests/adapters/filesystem_test.cpp)
  target_link_libraries(widetree_filesystem_test PRIVATE wide-tree-filesystem Threads::Threads)
  add_test(NAME wide-tree.filesystem COMMAND widetree_filesystem_test)
  if(WIN32 AND BUILD_SHARED_LIBS)
    set_tests_properties(wide-tree.filesystem PROPERTIES
      ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:wide-tree>"
    )
  endif()
endif()

if(WIDE_TREE_BUILD_QT)
  find_package(Qt6 6.4 REQUIRED COMPONENTS Widgets)
  add_library(wide-tree-qt STATIC qt/tree_model.cpp)
  target_link_libraries(wide-tree-qt PUBLIC wide-tree::wide-tree Qt6::Widgets)
  target_include_directories(wide-tree-qt PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/qt")

  add_executable(widetree_filesystem_browser ../examples/filesystem-browser/main.cpp)
  target_link_libraries(widetree_filesystem_browser PRIVATE wide-tree-filesystem wide-tree-qt Threads::Threads)

  if(WIDE_TREE_BUILD_TESTS)
    find_package(Qt6 6.4 REQUIRED COMPONENTS Test)
    add_executable(widetree_qt_test ../tests/adapters/qt_test.cpp)
    target_link_libraries(widetree_qt_test PRIVATE wide-tree-filesystem wide-tree-qt Qt6::Test)
    add_test(NAME wide-tree.qt COMMAND widetree_qt_test)
    set_tests_properties(wide-tree.qt PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    if(WIN32 AND BUILD_SHARED_LIBS)
      set_tests_properties(wide-tree.qt PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:wide-tree>"
      )
    endif()
  endif()

  if(WIDE_TREE_BUILD_BENCHMARKS)
    add_executable(widetree_qt_bench ../bench/end-to-end/qt_bench.cpp)
    target_link_libraries(widetree_qt_bench PRIVATE wide-tree-filesystem wide-tree-qt)
  endif()
endif()
