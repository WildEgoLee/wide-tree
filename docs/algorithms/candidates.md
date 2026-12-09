# GitHub 实现收录

核对日期：2026-12-09。wide-tree 基线：[445dcba](https://github.com/WildEgoLee/wide-tree/commit/445dcba574e404313eaf924026052231bec26a2d)。本页不复制上游源码或引入依赖。除明确附有本库实验的条目，以下均未跑 wide-tree 的原生 Windows/实际业务基准。

## 索引与搜索

### IDX-DENSE：分组哈希索引 + 连续值存储

**实验。** [本仓库独立 C++20 探针和原始口径](dense-index-probe.md)：云端 Linux/GCC，100k、1m 随机整数键，逐查询结果一致；不等于 Windows 或现有名称搜索提速。[unordered_dense v5.4.0 设计](https://github.com/martinus/unordered_dense/blob/6d8ee70d02c1aed774c0070129ced6e71dfaccbd/doc/design.md) · [基准](https://github.com/martinus/unordered_dense/blob/6d8ee70d02c1aed774c0070129ced6e71dfaccbd/doc/benchmarks.md) · [MIT](https://github.com/martinus/unordered_dense/blob/6d8ee70d02c1aed774c0070129ced6e71dfaccbd/LICENSE)。紧凑指纹组定位连续值数组，适合大量遍历和构建后少改动的 ID/符号查找；不是旧版 Robin Hood 实现。默认容器的插入、删除不保证引用稳定，上游也明确在其查找对比里不是最快。

- 控制组：排序数组 + 二分、预留容量的标准哈希表；分开记录构建、全遍历、命中/未命中查找、RSS 和改动比例。
- 对接文件名时，现有 `findName` 是精确、区分大小写、跳过根、同名取第一个 NodeId；不是模糊查询。借用字符串的索引不得活过快照，异步查找结果不能拿旧 NodeId 去定位新快照。零新增依赖的排序数组先过对照。
- 有真实重复查询再考虑为每个版本建索引。查询次数少或仍主要花在重新扫描时，坚持线性或排序数组基线。

### IDX-TRIE：静态前缀词典

**候选。** [MARISA v0.3.1](https://github.com/s-yata/marisa-trie/blob/3e87d53b78e15f2f43783d5e376561a8c9722051/include/marisa/trie.h) · [基准说明](https://github.com/s-yata/marisa-trie/blob/3e87d53b78e15f2f43783d5e376561a8c9722051/README.md) · [BSD-2-Clause 或 LGPL-2.1-or-later](https://github.com/s-yata/marisa-trie/blob/3e87d53b78e15f2f43783d5e376561a8c9722051/COPYING.md)。适合只读符号表、术语或路径前缀。不是任意子串、模糊查询或逐条在线更新。上游大字典的序列化尺寸不是本库 RSS；复核必须同时计原字符串池、字典、ID 映射和刷新时新旧副本。ASCII/CJK/emoji、NFC/NFD 不同字节和同名不同位置均与指定的语义对照。

### SEARCH-FUZZY：异步增量模糊匹配

**仅参考。** [Nucleo 固定契约](https://github.com/helix-editor/nucleo/blob/8c16d47cdfa9607d3e44df5f81c635c6f43c65ee/src/pattern.rs#L40-L70) · [MPL-2.0](https://github.com/helix-editor/nucleo/blob/8c16d47cdfa9607d3e44df5f81c635c6f43c65ee/LICENSE)。可参考其动态规划与旧查询前缀复用；退格、输入法替换或模式变化不能冒充 append。定位框的精确搜索保持原语义。只有实际消费者需要模糊 top-k，且 Rust 桥接后仍可复现收益才接入。Everything 是可选的 Windows 外部服务对照，不是可嵌入的开源索引。

## 集合

### SET-ROARING：对整数 ID 的压缩集合操作

**候选。** [CRoaring v5.6.1](https://github.com/RoaringBitmap/CRoaring/blob/f6f57182bdb7d2815e42e9b36a73a25b5e946937/include/roaring/roaring.h) · [论文](https://arxiv.org/abs/1709.07821) · [Apache-2.0 或 MIT](https://github.com/RoaringBitmap/CRoaring/blob/f6f57182bdb7d2815e42e9b36a73a25b5e946937/LICENSE)。按高位分块，块内选择稀疏数组、位图或连续区间，适合多条件 ID 集合反复求交，并/差/秩查询。对照有序 `vector<uint32_t>` 与密集 `uint64_t` 位图+`popcount`；把转存成本、只求数量和输出 ID 分开报告，在 0.1% / 1% / 10% / 50% 密度及聚簇、随机分布上对拍。小集合或密集有限整数域可优先用简单基线。固定版本的统一 benchmark [不构建于 Windows](https://github.com/RoaringBitmap/CRoaring/blob/f6f57182bdb7d2815e42e9b36a73a25b5e946937/benchmarks/CMakeLists.txt#L1-L26)，需要本地 MSVC 对照；不换 V1 展开位图。


## 空间查询

### SPATIAL-BOX：静态二维包围盒查找

**候选。** [Flatbush C++ 固定版本](https://github.com/chusitoo/flatbush/blob/0c4c474d57d0fe13ae2feea4653b8664556e10db/README.md) · [MIT 及第三方声明](https://github.com/chusitoo/flatbush/blob/0c4c474d57d0fe13ae2feea4653b8664556e10db/LICENSE)。沿 Hilbert 序把包围盒整理成紧凑 R 树；visitor 可流式消费结果，不必构造全部 ID 数组。适用于不可变 CAD/2D 布局的框选、视口裁剪和碰撞预筛，**包围盒命中不是精确曲线命中**。

- 基线用紧凑数组线性扫描；已有 Boost 时补 [Boost.Geometry R-tree](https://www.boost.org/latest/libs/geometry/doc/html/geometry/spatial_indexes/rtree_quickstart.html) 的打包构建，两种返回方式分别与等价基线比较。
- 固定数据 100k/1m，覆盖聚簇、细长大重叠、窗口框选、小窗口、零面积和相切边界。比较完整排序后的结果 ID 和命中数，不依赖遍历顺序；另计构建/重建、热查询 P95、两代共存时内存。
- 高频编辑导致反复全量重建，或大多数查询命中大半场景时，不默认采用。**作为首个与树无关的业务试验**，先选代表性的 2D 负载，而不是把新结构嵌入树投影。

## 序列

### SEQ-MEASURED：持久序列与按权重寻址

**仅参考。** [Zed sum_tree B+ 结构](https://github.com/zed-industries/zed/blob/5d6de5677de5feea19f3427ac9efd9e514cbb663/crates/sum_tree/src/sum_tree.rs#L170-L177) · [按摘要跳过子树](https://github.com/zed-industries/zed/blob/5d6de5677de5feea19f3427ac9efd9e514cbb663/crates/sum_tree/src/cursor.rs#L456-L491) · [该 crate 的 Apache-2.0](https://github.com/zed-industries/zed/blob/5d6de5677de5feea19f3427ac9efd9e514cbb663/crates/sum_tree/LICENSE-APACHE)。内部节点合并子树摘要，路径复制共享剩余部分；可按行数、字节或非负时长定位，不自动解决业务 ID 查找。等权元素、需要版本共享时，可以先试现成 C++ [immer flex_vector](https://github.com/arximboldi/immer/blob/5875f7739a6c642ad58cbedadb509c86d421217e/immer/flex_vector.hpp#L29-L65)（[BSL-1.0](https://github.com/arximboldi/immer/blob/5875f7739a6c642ad58cbedadb509c86d421217e/LICENSE)）；它不会让任意权重或现有前缀和自动变快。

对照 `vector + prefix`，节点数 N 和段数 S 分开；读 64 行、首中尾拼接、共享快照后的编辑分别计时，校验旧版不变。普通百万节点、少段、读多写少时保留现有结构。没有现成 CPU/RSS 证据时不替换 V1。

## 快照与增量发布

### SNAP-SPLICE：对两个有序快照做归并差分

**候选。** [VS Code sortedDiff 源码](https://github.com/microsoft/vscode/blob/c3caba203c10911d92bfb98b50b3cd8aa875d30f/src/vs/base/common/arrays.ts#L214-L269) · [测试](https://github.com/microsoft/vscode/blob/c3caba203c10911d92bfb98b50b3cd8aa875d30f/src/vs/base/test/common/arrays.test.ts#L84-L128) · [MIT](https://github.com/microsoft/vscode/blob/c3caba203c10911d92bfb98b50b3cd8aa875d30f/LICENSE.txt)。用同一全序和稳定唯一键归并两个快照，把相邻增删合成原坐标范围。比较次数为 O(n+m)，不是 O(改动数)；同键的 payload 变化另判，逆序应用或维护偏移。适用于 CAD 图层表、资产列表和日志索引。小改动与高交错变更都测，并分别记录比较数、修改行数、发通知数和回放结果。一个 splice 也可能替换整表。

验证轮次：固定种子 0x57494445 的独立 JavaScript 范围模型做了 2,048 组重放，全部逐项还原目标；这是机制校验，不是提交的 C++ 实现或性能报告。10 万旧键仅插一项仍做 100,001 次键比较；全换成无交集的交错键时可以只输出一个区间，仍做了 199,999 次比较。

### SNAP-PUBLISH：不发布过期任务结果

**仅参考。** [AndroidX AsyncListDiffer 的代际检查](https://github.com/androidx/androidx/blob/6110df3892b44bc413f97a84e20d0a4df0741288/recyclerview/recyclerview/src/main/java/androidx/recyclerview/widget/AsyncListDiffer.java#L343-L365)（该文件 Apache-2.0）。多任务并发只允许最新代提交，弃旧结果不等于停止旧计算。wide-tree 示例已有单飞和快照替换，不为了仿写而新增并发。Qt 必须按每组 begin → 一致的中间态 → end 发布；不能拿按 ID 排序的差分直接去改不同顺序的可见行。状态验证失败或改动暴发时回退一次 reset。

## 工程适配

- **IO-WINSTAT 候选**：[CPython 3.13.0 的按名读取与回退](https://github.com/python/cpython/blob/60403a5409ff2c3f3b07dd2ca91a7a3e096839c7/Modules/posixmodule.c#L2159-L2189) · [字段映射](https://github.com/python/cpython/blob/60403a5409ff2c3f3b07dd2ca91a7a3e096839c7/Python/fileutils.c#L1157-L1184) · [PSF 许可](https://github.com/python/cpython/blob/60403a5409ff2c3f3b07dd2ca91a7a3e096839c7/LICENSE#L61-L76)。现有 Windows 路径对普通项开句柄，再读 FileIdInfo、FileBasicInfo、FileStandardInfo。优先做普通本地文件的能力探测：按名读能等价返回卷号、128 位文件 ID、创建时间、链接数和属性才启用；目录、reparse、不支持或不可信结果沿用句柄路径。枚举返回已含部分字段也不能假设它包含链接数。用含扫描根外硬链接、目录可列但属性读取被拒、并发改名的 NTFS/SMB 对照，比较扫描 + 发布 P95 与身份等价，不能把错误目录当空目录。
- **IO-WATCH 仅参考**：[.NET 9 的代次过滤和溢出](https://github.com/dotnet/runtime/blob/9d5a6a9aa463d6d10b0b0ba6d5982cc82f363dc3/src/libraries/System.IO.FileSystem.Watcher/src/System/IO/FileSystemWatcher.Win32.cs#L210-L247) · [MIT](https://github.com/dotnet/runtime/blob/9d5a6a9aa463d6d10b0b0ba6d5982cc82f363dc3/LICENSE.TXT)。只把 Windows 通知当作失效提示；遇溢出、断连、丢失配对或未知范围，受控重扫并保持上个完整快照；网络通知缓冲遵循 [Windows 文档](https://learn.microsoft.com/windows/win32/api/winbase/nf-winbase-readdirectorychangesw) 的 64 KiB 限制。长期驻留消费者确实需要即时更新再接入。对于已开的目录句柄，另可参考 [Boost.Filesystem 批量枚举](https://github.com/boostorg/filesystem/blob/41a990ef14760d487c8c3b234f5e3e59178140df/src/directory.cpp#L827-L880)（BSL-1.0）；批量表的 ID 不能替代链接数。
- **UI-ROLE-BATCH 候选**：[同版 Qt delegate 批量读取角色](https://github.com/qt/qtbase/blob/f1136de66638060b8a1ab9bc0cdf1a91dcb5ec01/src/widgets/itemviews/qstyleditemdelegate.cpp#L255-L269) · [默认 multiData 逐个调用 data](https://github.com/qt/qtbase/blob/f1136de66638060b8a1ab9bc0cdf1a91dcb5ec01/src/corelib/itemmodels/qabstractitemmodel.cpp#L3663-L3701)。使用已有 Qt 公开 API，不复制 Qt 源码。只在适配器里批量取同一行数据；保持不支持角色的清空语义和现有通知合同。A/B/C 比较旧实现、解投影前过滤不支持角色、完整批量接口。先计每次绘制的投影读取次数，再实测滚动和定位 P95；只减调用数没有稳定 GUI 收益就不合。

## 本仓库优先级

当前 [E1](../e1-closeout.md) 的 10 万节点案例中，扫描加构建约 420–555 ms，wide-tree 交互端的快照重放与绘制为 3.31–7.81 ms；头部展开/折叠 P50 为 3.52 ms，原生 Qt 8.05 ms。它们来自 Linux Qt offscreen，不是 Windows/SMB 测量。wide-tree 自身优先跑 IO-WINSTAT 与 Windows 分段计时，独立集合不因这条优化线而改 V1。所有待测项只在确认消费者与端到端瓶颈后晋级。
