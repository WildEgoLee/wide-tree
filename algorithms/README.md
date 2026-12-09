# 可直接复用的算法

源码随仓库保存。这里的目标独立于树投影，**不联网下载、不依赖 Qt，不改默认构建或原有安装包**。用源码集成时，按需链接下面的目标；也可单独添加对应 include 目录。

| 算法 | CMake 目标 | 入口 | 边界 |
| --- | --- | --- | --- |
| 连续存储分组哈希 | `wide-tree::dense_index` | `<ankerl/unordered_dense.h>`，`ankerl::unordered_dense::map/set` | 无排序；插入、删除可能让引用或迭代器失效 |
| 静态 2D 包围盒索引 | `wide-tree::flatbush` | `<flatbush.h>`，`flatbush::FlatbushBuilder` | 相交含贴边，ID 为每次构建的插入序号；改位置要重建，不是精确几何求交 |
| 有序快照差分 | `wide-tree::sorted_delta` | `<widetree/algorithms/sorted_delta.hpp>`，`widetree::algorithms::sorted_splices` | 输入已按同一比较器排序；等价键按顺序配对，不判断同键载荷修改 |

```cmake
set(WIDE_TREE_BUILD_ALGORITHMS ON)
add_subdirectory(wide-tree)
target_link_libraries(my_app PRIVATE wide-tree::flatbush)
```

```cpp
#include <flatbush.h>

flatbush::FlatbushBuilder<double> builder(2);
builder.add(flatbush::Box<double>{0, 0, 5, 4});
builder.add(flatbush::Box<double>{8, 8, 10, 10});
const auto index = builder.finish();
const auto hits = index.search(flatbush::Box<double>{5, 2, 7, 3}); // {0}
```

快照差分输出源、目标中的原始偏移；顺序重放时复制未改变区间并从新快照取插入区间。若原地更新，用累计偏移，或逆序处理；同键载荷比较是调用方的责任。

## 上游与许可

- [unordered_dense v5.4.0](https://github.com/martinus/unordered_dense/tree/6d8ee70d02c1aed774c0070129ced6e71dfaccbd)：按固定提交原样收录入口头与必需的 `stl.h`，不包含可选分配器、序列化辅助头、模块构建、上游测试资产。见 [MIT 许可证](vendor/unordered_dense/LICENSE) 和源码内通知。
- [Flatbush C++](https://github.com/chusitoo/flatbush/tree/0c4c474d57d0fe13ae2feea4653b8664556e10db)：原样收录单头文件。[原许可证](vendor/flatbush/LICENSE) 包含 Boost.Core BSL-1.0 通知，另保存 [Flatbush JS ISC 通知](vendor/flatbush/FLATBUSH-JS-ISC.txt)。
- [VS Code sortedDiff](https://github.com/microsoft/vscode/blob/c3caba203c10911d92bfb98b50b3cd8aa875d30f/src/vs/base/common/arrays.ts)：这里是按其排序归并和原始坐标语义做的 C++20 移植，接口改为回调和区间，不是直接复制 TypeScript。[MIT 通知](licenses/vscode-MIT.txt)。

## 验证

```sh
cmake -S . -B build/collection -DCMAKE_BUILD_TYPE=Release -DWIDE_TREE_BUILD_ALGORITHMS=ON -DWIDE_TREE_BUILD_BENCHMARKS=ON
cmake --build build/collection --config Release
ctest --test-dir build/collection -C Release --output-on-failure
```

校验包括：5 万次哈希修改对照标准库、515 个二维查询对照线性扫描（含贴边、重复几何、访问者提前停止）、65,536 对有序快照回放（另测重复键、降序、替换、同键载荷不报差分）。[整数索引性能对照](../docs/algorithms/dense-index-probe.md) 只代表其合成负载；空间索引未宣称 CAD 实际提速。

压缩位图、带权序列及 Windows I/O 仍是[候选或参考](../docs/algorithms/candidates.md)，不是已随库提供的源码。
