# Project 2 实现说明

实验2（Project 2：B+ 树索引）在独立分支 `project2` 完成，基于 `main` 上实验1 的 P1 实现，**未修改任何 P1 文件**。

## 实现模块

| 模块 | 作用 | 主要文件 |
| --- | --- | --- |
| B+Tree Page | 页面公共头：页类型、大小、父页、最大/最小容量 | `src/include/storage/page/b_plus_tree_page.h`<br>`src/storage/page/b_plus_tree_page.cpp` |
| Internal Page | 内部节点：有序索引键与子页指针，查找/插入/删除/分裂/合并 | `src/include/storage/page/b_plus_tree_internal_page.h`<br>`src/storage/page/b_plus_tree_internal_page.cpp` |
| Leaf Page | 叶子节点：有序键值对、next 指针、分裂/合并/借位 | `src/include/storage/page/b_plus_tree_leaf_page.h`<br>`src/storage/page/b_plus_tree_leaf_page.cpp` |
| Index Iterator | 沿叶子链表进行范围扫描的迭代器 | `src/include/storage/index/index_iterator.h`<br>`src/storage/index/index_iterator.cpp` |
| B+Tree | 主逻辑：点查、插入、删除、根管理、并发 latch crabbing | `src/include/storage/index/b_plus_tree.h`<br>`src/storage/index/b_plus_tree.cpp` |

## 实现要点

### 页面类

页头保存 `page_type`、`lsn`、`size`、`max_size`、`parent_page_id`、`page_id`，叶子页额外保存 `next_page_id`。
`GetMinSize()`：根叶为 1，根内部页为 2，其他页为 `max_size / 2`。所有键有序存放，查找使用二分。

### 插入

自根向下定位叶子；若键已存在则返回 false（只支持唯一键）。插入后若 `size == max_size` 立即分裂：
叶子分裂时把右半移到新叶并维护 `next_page_id` 链；内部页分裂时中间键上提到父节点；
父节点满则递归分裂，直到产生新根。根页 id 变化时更新 header page。

### 删除

定位叶子后删除键。若叶子下溢（`size < min_size`），先尝试向兄弟借位（重分配），
兄弟无富余则合并；合并会下推父键并删除被合并页的映射，父节点不足时递归处理。
根为内部页且只剩 1 个子节点时，该子节点成为新根；根叶被删空时树变空。

### 迭代器

`IndexIterator` 保存当前叶子页指针与页内下标，`operator++` 沿 `next_page_id` 前进，
`Begin()` / `Begin(key)` / `End()` 支持按 key 起始的范围扫描与 for-each。

### 并发（latch crabbing）

- **Search**：沿路径加读锁，拿到子页后即可释放父页锁；
- **Insert**：沿路径加写锁，子页安全（`size + 1 < max_size`）时释放全部祖先锁；
- **Delete**：沿路径加写锁，子页安全（`size > min_size`）时释放祖先锁；
- 页锁通过 `Transaction` 的 page set 管理，`UnlockAndUnpinAll` 统一解锁并 unpin。

## 关键问题与修复

1. **分裂阈值与 crabbing 安全判据差 1**
   页面在 `size == max_size` 时立即分裂，安全判据却写成 `size < max_size`，导致祖先锁被提前释放，
   后续父链查找变成「子→父」逆序加锁，会与并发下降遍历死锁。统一为 `size + 1 < max_size` 才安全。

2. **`InsertIntoParent` 依赖 `parent_page_id_` 的竞态**
   父节点分裂时会重写所有子页的 parent 指针（未加锁），另一线程可能读到旧值。
   改为从已持有的 page set 锁链中取前驱作为父节点，不再依赖 parent 指针。

3. **叶归属判据错误**
   原用 `key <= leaf->KeyAt(size - 1)`（本页最大键）判断 key 是否属于该叶。
   B+ 树的叶覆盖的是半开区间 `[本页首键, 右兄弟首键)`，比本页最大键更大的待插键仍属于本页
   （会追加到末尾）。改为读取右兄弟首键作为上界。

## 测试与验收

```bash
# 在 project2 分支构建后
make b_plus_tree_insert_test b_plus_tree_delete_test b_plus_tree_concurrent_test -j$(nproc)

setarch x86_64 -R ./test/b_plus_tree_insert_test
setarch x86_64 -R ./test/b_plus_tree_delete_test
setarch x86_64 -R ./test/b_plus_tree_concurrent_test
```

| 测试 | 结果 |
| --- | --- |
| `b_plus_tree_insert_test` | **3/3 PASS**（InsertTest1、InsertTest2、ScaleTestC1） |
| `b_plus_tree_delete_test` | **2/2 PASS**（已解锁 DISABLED 用例） |
| `b_plus_tree_concurrent_test` | **5/5 PASS**（InsertTest1/2、DeleteTest1/2、MixTest） |

运行截图：

![insert test](p2/screenshots/p2_insert_test.png)

![delete test](p2/screenshots/p2_delete_test.png)

![concurrent test](p2/screenshots/p2_concurrent_test.png)

## 提交文件

`submit-p2` 目标会打包以下文件（与课程要求一致）：

```text
src/include/storage/page/b_plus_tree_page.h
src/storage/page/b_plus_tree_page.cpp
src/include/storage/page/b_plus_tree_internal_page.h
src/storage/page/b_plus_tree_internal_page.cpp
src/include/storage/page/b_plus_tree_leaf_page.h
src/storage/page/b_plus_tree_leaf_page.cpp
src/include/storage/index/index_iterator.h
src/storage/index/index_iterator.cpp
src/include/storage/index/b_plus_tree.h
src/storage/index/b_plus_tree.cpp
```

## 已知限制

- `b_plus_tree_contention_test` 的 Ratio 约为 4.06（无锁版本反而更慢），原因是并发分裂时
  `FindLeafPage` 采用「释放全部锁 + 从根重试」的保守策略，在 `leaf_size=2` 的极端场景下重试较多。
  功能正确性不受影响；如需性能优化，可改为乐观锁（读锁下降、到叶升级写锁）。
- 本机 WSL 的 ASan 与内核 6.18 存在 ASLR 兼容问题，测试直接运行有约 20~40% 概率随机 segfault
  （与作业无关的 `type_test` 也会崩）。用 `setarch x86_64 -R` 运行即可稳定。
