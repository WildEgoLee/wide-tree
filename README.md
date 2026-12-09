# wide-tree

面向实际工程的 **C++20 高性能算法集合**。从超宽树投影出发，收录可验证、可独立复用的索引、集合、空间查询、序列和快照算法。

- [已收录的算法源码与接入方式](algorithms/README.md)（分组哈希、静态空间索引、有序差分）
- [算法集合与收录规则](docs/algorithms/README.md)
- [上游实现、适用边界与对照](docs/algorithms/candidates.md)
- [独立实验：整数索引三方对照](docs/algorithms/dense-index-probe.md)

**树投影是默认构建的模块。** 它保持原有 CMake 目标、API 和不可变快照契约：一个节点可有一百万个孩子，展开、跳转、折叠和恢复仍保持紧凑的段表示。下文的构建和契约说明专指这个模块。

## 首版冻结

- 快照不可变，子节点顺序固定，行高固定。
- 折叠只清掉该节点自己的展开偏好，后代偏好保留。
- 排序、过滤、异步分页不进核心。需要时由调用方重建，或直接接收 `ChangeKind::Reset`。
- 不提供语义含糊的 `expand(NodeId)`。可见行用 `expandAt` / `collapseAt`，隐藏节点用 `reveal`（只打开祖先，不展开目标自己）。

权威数据是展开位图。稀疏索引只为恢复加速。段数组只表示当前可见结构。`isExpanded(id)` 不是“它的孩子正在屏幕上”。

## 构建

要求 C++20。使用 CMake 3.22 或更新版本构建，默认生成静态库。配置时添加 `-DBUILD_SHARED_LIBS=ON` 可生成动态库。

```sh
cmake -S . -B build/cmake -DCMAKE_BUILD_TYPE=Release
cmake --build build/cmake --config Release
ctest --test-dir build/cmake -C Release --output-on-failure
cmake --install build/cmake --config Release --prefix build/install
```

### 在其他 CMake 工程中使用

通过安装包引用时，把安装前缀加入消费工程的 `CMAKE_PREFIX_PATH`，再链接导出的目标。

```cmake
find_package(wide-tree 1.0 CONFIG REQUIRED)
target_link_libraries(my_app PRIVATE wide-tree::wide-tree)
```

源码集成也链接同一个目标。可以把源码放入项目并调用 `add_subdirectory(external/wide-tree)`，或者用 `FetchContent` 加载同一份源码。

```cmake
include(FetchContent)
FetchContent_Declare(wide-tree
  SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/external/wide-tree"
)
FetchContent_MakeAvailable(wide-tree)
target_link_libraries(my_app PRIVATE wide-tree::wide-tree)
```

也可通过 `GIT_REPOSITORY` 和 `GIT_TAG` 获取包含 CMake 文件的固定版本。使用动态库时，应用需能加载对应共享库。Windows 部署时可将安装目录 `bin` 中的 DLL 放到应用可执行文件旁。

作为子项目时，`WIDE_TREE_BUILD_TESTS` 和 `WIDE_TREE_INSTALL` 默认关闭。独立构建时两者默认开启。`WIDE_TREE_BUILD_BENCHMARKS=ON` 可构建微基准。

### Makefile

```sh
make test
make asan
```

`make test` 会跑验收：一百万个孩子、首屏、第 800000 行附近、展开带后代的节点、折叠父节点再展开并恢复、重复操作后段数稳定、旧 `RowRef` 被拒绝。

`make bench` 只打印微基准，不作为正确性门禁。它在同一套三种形状上采样 N、可达展开记录 K 和段数 S，用来看位图拷贝、段重建和稀疏索引分别在哪一档变贵。实测和阈值见 [docs/bench-baseline.md](docs/bench-baseline.md)。

## 最小调用

```cpp
#include "widetree/widetree.hpp"

widetree::TreeBuilder builder(nodeCount);
builder.setRoot(root);
builder.addChildRange(root, firstChild, fanout);
auto built = builder.build();

widetree::TreeView view;
view.reset(built.snapshot);

widetree::VisibleRow screen[100];
view.expandAt(*view.rowRef(0));
view.getVisibleRows(0, screen);
```

修改接口返回 `ProjectionChange`，核心里没有用户回调，避免展开尚未提交又重入折叠。展开图标所在的那一行在 `iconRows` 里，不能只根据后代的插入删除去刷新。

`RowRef` 同时绑着快照 id 和投影版本。重复展开、对叶子展开、纯绘制状态都不会让它失效。

## 明确不做

变高行、DAG、同一个 `NodeId` 出现在多处、`O(1)` 的 `isVisible`、修改路径上的零分配、池化索引、带权段树。段数组是否换成树，看段数 `S` 和修改频率，不看节点是否过百万。

契约细节见 [docs/v1-contract.md](docs/v1-contract.md)。

当前阶段目标与验收见 [E1 工程适应性](docs/engineering-adaptability.md)。

文件系统适配可用 `-DWIDE_TREE_BUILD_FILESYSTEM=ON` 构建。安装 Qt 6.4 或更新版本的 Widgets 和 Test 开发组件后，`-DWIDE_TREE_BUILD_QT=ON` 可构建 Qt 适配和可运行的目录浏览器。真实目录验收及原生 Qt 对照见 [E1 验收记录](docs/e1-closeout.md)。

## 许可

MIT
