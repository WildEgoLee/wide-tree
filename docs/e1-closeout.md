# E1 验收记录

本轮验收覆盖 CMake 消费、真实文件系统快照、Qt 表格适配、刷新与状态迁移，以及与原生 Qt 树控件的端到端对照。

## 构建与消费

Windows 的静态库和 DLL 核心测试原本均通过。独立消费测试随后在 `FetchContent` 中失败，原生路径 `D:\a\…` 被写入生成的 CMake 子工程，`\a` 被解释为非法转义。消费工程先把路径规范化为 CMake 格式。修复后，原生 MSVC 的静态库与 DLL 均通过 `add_subdirectory`、`FetchContent` 和搬迁安装目录后的 `find_package`。GCC 和 Clang 的同一矩阵也通过。 [失败运行](https://github.com/WildEgoLee/wide-tree/actions/runs/47051258984) · [修复后运行](https://github.com/WildEgoLee/wide-tree/actions/runs/47051795171)

## 文件系统、状态与 Qt

- 文件系统适配器扫描真实目录，排序后构建不可变快照。Windows 使用卷与文件 ID、创建时间，POSIX 使用设备与 inode，并在系统提供时记录出生时间。普通文件和目录的重命名可按身份恢复状态。硬链接以相对路径区分，同一文件的链接数变化或硬链接改名可能使旧身份失效。缺少出生时间的文件系统也可能复用已删除对象的 inode。
- 状态以文件身份保存，`NodeId` 随快照重新分配。测试覆盖新增、删除、两级重命名、按名称搜索、旧 `RowRef` 失效、隐藏后代的展开偏好和多视图独立状态。选中项存续且可见时恢复；已删除或仍处于折叠祖先下的选中项从控件中清除。
- 示例在工作线程扫描和重放状态，主线程收到完整结果后替换模型。刷新失败时保留原快照。扫描将符号链接和目录重解析点作为叶子处理。独立复审曾复现排队目录被改成符号链接后读入外部条目。加入目录身份复查和重复身份检测后，同一探针得到明确的刷新失败。扫描属于并发修改下的尽力读取，身份复查与打开目录之间仍存在竞争窗口。
- Qt 模型在暂存的段式投影上执行更改。`beginInsertRows`、`beginRemoveRows` 的同步回调看到旧数据，段投影在配对的 `end` 之前切换。快照替换走模型重置，展开图标单独发出数据变更。测试用真实 `QTableView`、`QAbstractItemModelTester` 和持久索引检查通知顺序、重入保护、行迁移和重置后的选择。
- 独立复审另外确认了根目录同名搜索、快照创建入口、高段数与保留状态刷新对照。根同名搜索已有回归测试，快照只能由扫描发布。两种 Qt 方案均独立跑通了真实文件夹的状态恢复。

## 端到端对照

两个程序使用同一真实目录、同一份业务快照和名称搜索实现。原生基线使用 `QTreeView + QAbstractItemModel`，按需通过拓扑生成索引，行高统一为 22 像素，关闭动画。wide-tree 使用定高 `QTableView` 和段式模型。两边在同一 CPU 核、Qt 6.8.2 offscreen、GCC 14.2 Release 下运行，视口大小相同，每个交互重复 21 次。表中 P50、P95 为三次进程运行各自统计值的中位数。刷新发布行记录一次操作每进程的三次中位数，包含状态重放、模型发布和绘制，独立于重新扫描时间。该同步计时与示例把 wide-tree 状态重放放在后台的做法有区别。

| 形状与操作 | 原生 P50 / P95（ms） | wide-tree P50 / P95（ms） |
| --- | ---: | ---: |
| 100,003 节点，头部展开再折叠 | 8.05 / 10.45 | 3.52 / 5.43 |
| 100,003 节点，尾部展开再折叠 | 7.33 / 8.75 | 3.59 / 5.44 |
| 100,003 节点，搜索、滚动定位再折叠 | 6.65 / 8.64 | 7.43 / 8.59 |
| 104,099 节点，预展开 4,096 组，头部展开再折叠 | 7.51 / 9.50 | 3.76 / 4.83 |
| 104,099 节点，预展开 4,096 组，尾部展开再折叠 | 7.24 / 9.03 | 3.66 / 4.59 |
| 104,099 节点，预展开 4,096 组，搜索、滚动定位再折叠 | 6.78 / 8.76 | 7.41 / 9.77 |

| 形状 | 刷新重放与绘制（ms），原生 / wide-tree | 展开后 RSS（MiB），原生 / wide-tree | 进程峰值 RSS（MiB），原生 / wide-tree |
| --- | ---: | ---: | ---: |
| 100,003 节点 | 7.30 / 3.31 | 45.5 / 39.8 | 76.6 / 73.7 |
| 104,099 节点，预展开 4,096 组 | 11.23 / 7.81 | 46.9 / 42.9 | 78.9 / 75.8 |

同一份快照的扫描与构建在这些运行中耗时约 420–555 ms，是完整刷新的主要成本。wide-tree 在展开与折叠上耗时较低，原生树在搜索组合操作中取得较低的 P50。预展开用例在 wide-tree 中产生 8,193 个初始段，Qt 适配器的暂存复制成本随段数增长。offscreen 数据覆盖 Qt 事件和视口绘制，桌面合成器与实际输入设备延迟需在部署环境另测。

## 复现

```sh
cmake -S . -B build/e1 -DCMAKE_BUILD_TYPE=Release \
  -DWIDE_TREE_BUILD_QT=ON -DWIDE_TREE_BUILD_BENCHMARKS=ON
cmake --build build/e1 --parallel
ctest --test-dir build/e1 --output-on-failure

python3 bench/end-to-end/make_fixture.py build/e1/fixture 100000
python3 bench/end-to-end/make_fixture.py build/e1/fixture-split 100000 --split-groups 4096
QT_QPA_PLATFORM=offscreen build/e1/adapters/widetree_qt_bench build/e1/fixture native
QT_QPA_PLATFORM=offscreen build/e1/adapters/widetree_qt_bench build/e1/fixture wide
build/e1/adapters/widetree_filesystem_browser /path/to/directory
```

本次以 Linux Qt 和十万级真实文件系统负载完成 E1 的首个工程闭环。百万级 GUI 文件负载、原生 Windows Qt、业务排序和过滤，以及其他业务源和 GUI 框架仍属后续验证范围。核心跨平台验收使用现有测试与独立消费矩阵。
