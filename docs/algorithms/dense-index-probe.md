# 整数索引对照：分组哈希、标准哈希与排序数组

**状态：已运行的独立实验。** 程序位于 [bench/algorithms/dense_index_probe.cpp](../../bench/algorithms/dense_index_probe.cpp)，不参与默认构建。既有树投影及 CMake 安装包无改动。

## 样本与公平性

Linux x86-64，Intel Xeon Platinum 8573C，Debian GCC 14.2.0，单核绑定，`-std=c++20 -O3 -DNDEBUG`。依赖外部 [unordered_dense 固定上游](https://github.com/martinus/unordered_dense/tree/6d8ee70d02c1aed774c0070129ced6e71dfaccbd)，MIT；仓库不内置这两个头文件。

固定种子、去重的随机 uint64 键映射到 uint64 值。每种规模做 3 轮，轮换执行顺序，各指标分别取中位数。三者都预留容量。输入生成、容器销毁和计时前逐查询对拍不计时；建表包含数据填充（排序数组还包含排序）。命中和未命中各占一半；所有查询先逐条比对真值，同时检查遍历 checksum。记录的是暖查找和连续遍历，不是 P95、RSS 或 UI 时间；各库使用原生默认哈希和负载策略，并非仅隔离数据布局。

| 元素数 | 实现 | 建表 ms | 查找 ns/次 | 遍历 ns/项 |
| ---: | --- | ---: | ---: | ---: |
| 100,000 | std::unordered_map | 4.62 | 41.99 | 9.49 |
| 100,000 | unordered_dense | 1.13 | 17.62 | 0.68 |
| 100,000 | 排序数组 + 二分 | 7.75 | 141.92 | 0.65 |
| 1,000,000 | std::unordered_map | 89.50 | 56.20 | 21.57 |
| 1,000,000 | unordered_dense | 27.80 | 22.11 | 0.94 |
| 1,000,000 | 排序数组 + 二分 | 90.98 | 292.22 | 0.76 |

100k / 1m 三方逐条对拍通过，遍历 checksum 分别为 `13600734236163335313` / `15475333479616676498`。这个输入下查找更适合带索引的连续布局，而**只遍历时排序数组仍更快**。未测字符串、重复值、动态删改、内存占用，也未测试 Windows、Qt 或实际 CAD。不要用这个结果替换现有名称查找或默认加入依赖。

## 复现（Linux）

使用独立位置下载或检出上面固定的上游版本；需要 `include/ankerl/unordered_dense.h` 与 `include/ankerl/stl.h`。由调用者选择本机可用的 CPU 核。

```sh
g++ -std=c++20 -O3 -DNDEBUG -Wall -Wextra -pedantic \
  -I/path/to/unordered_dense/include bench/algorithms/dense_index_probe.cpp -o /tmp/dense_index_probe
taskset -c 0 /tmp/dense_index_probe
```
