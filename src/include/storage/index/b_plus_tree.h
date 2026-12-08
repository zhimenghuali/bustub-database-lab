//===----------------------------------------------------------------------===//
//
//                         CMU-DB Project (15-445/645)
//                         ***DO NO SHARE PUBLICLY***
//
// Identification: src/include/index/b_plus_tree.h
//
// Copyright (c) 2018, Carnegie Mellon University Database Group
//
//===----------------------------------------------------------------------===//
#pragma once

#include <mutex>  // NOLINT
#include <queue>
#include <string>
#include <vector>

#include "concurrency/transaction.h"
#include "storage/index/index_iterator.h"
#include "storage/page/b_plus_tree_internal_page.h"
#include "storage/page/b_plus_tree_leaf_page.h"

namespace bustub {

class BPlusTreeUndoLog;

#define BPLUSTREE_TYPE BPlusTree<KeyType, ValueType, KeyComparator>

/**
 * Main class providing the API for the Interactive B+ Tree.
 *
 * Implementation of simple b+ tree data structure where internal pages direct
 * the search and leaf pages contain actual data.
 * (1) We only support unique key
 * (2) support insert & remove
 * (3) The structure should shrink and grow dynamically
 * (4) Implement index iterator for range scan
 */
INDEX_TEMPLATE_ARGUMENTS
class BPlusTree {
  using InternalPage = BPlusTreeInternalPage<KeyType, page_id_t, KeyComparator>;
  using LeafPage = BPlusTreeLeafPage<KeyType, ValueType, KeyComparator>;

 public:
  explicit BPlusTree(std::string name, BufferPoolManager *buffer_pool_manager, const KeyComparator &comparator,
                     int leaf_max_size = LEAF_PAGE_SIZE, int internal_max_size = INTERNAL_PAGE_SIZE);

  // Returns true if this B+ tree has no keys and values.
  auto IsEmpty() const -> bool;

  // 插入成功返回 true；重复键或修改前资源不足返回 false，修改中取页失败则回滚并抛出异常。
  auto Insert(const KeyType &key, const ValueType &value, Transaction *transaction = nullptr) -> bool;

  // 删除叶项；取页或重平衡资源不足时回滚并抛出 OUT_OF_MEMORY。
  void Remove(const KeyType &key, Transaction *transaction = nullptr);

  // 查询不存在或空树返回 false，无法获取页时抛出 OUT_OF_MEMORY。
  auto GetValue(const KeyType &key, std::vector<ValueType> *result, Transaction *transaction = nullptr) -> bool;

  // return the page id of the root node
  auto GetRootPageId() -> page_id_t;

  // 范围扫描及其迭代器存活期间要求调用方排除并发写入；取页失败抛出 OUT_OF_MEMORY。
  auto Begin() -> INDEXITERATOR_TYPE;
  auto Begin(const KeyType &key) -> INDEXITERATOR_TYPE;
  auto End() -> INDEXITERATOR_TYPE;

  // print the B+ tree
  void Print(BufferPoolManager *bpm);

  // draw the B+ tree
  void Draw(BufferPoolManager *bpm, const std::string &outf);

  // read data from file and insert one by one
  void InsertFromFile(const std::string &file_name, Transaction *transaction = nullptr);

  // read data from file and remove one by one
  void RemoveFromFile(const std::string &file_name, Transaction *transaction = nullptr);

 private:
  enum class Operation { READ, INSERT, DELETE };

  void UpdateRootPageId(Page *header_page);

  /** 叶页达到容量时分裂，内部页超过容量时分裂。 */
  auto NeedsSplitOnInsert(const BPlusTreePage *node) const -> bool;

  /** 通过 latch crabbing 找到叶页，安全后释放祖先页和根 latch。 */
  auto FindLeafPage(const KeyType &key, Operation op, Transaction *transaction, std::unique_lock<std::mutex> &root_lock)
      -> Page *;
  /** Release every latch held through `transaction`'s page set and unpin the pages. */
  void UnlockAndUnpinAll(Transaction *transaction, Operation op, bool is_dirty = true);
  /** Find an already latched page in the transaction's page set. */
  auto FindLatchedPage(Transaction *transaction, page_id_t page_id) -> Page *;
  struct SplitPage {
    page_id_t id;
    Page *page;
  };
  /** Propagate a split to the parent chain. */
  auto InsertIntoParent(Page *old_page, const KeyType &key, Transaction *transaction,
                        typename std::vector<SplitPage>::iterator right_page, Page *header_page,
                        BPlusTreeUndoLog &undo) -> bool;
  /** 释放 latch 链末尾已处理的写页。 */
  void ReleaseWritePage(Transaction *transaction);
  /** 返回 false 时由调用方恢复整个删除路径。 */
  auto CoalesceOrRedistribute(BPlusTreePage *node, Transaction *transaction, BPlusTreeUndoLog &undo) -> bool;
  auto Coalesce(BPlusTreePage *left, BPlusTreePage *right, InternalPage *parent, int right_index,
                Transaction *transaction, BPlusTreeUndoLog &undo) -> bool;
  auto Redistribute(BPlusTreePage *left, BPlusTreePage *right, InternalPage *parent, int right_index,
                    bool borrow_from_left, Transaction *transaction, BPlusTreeUndoLog &undo) -> bool;
  /** 收缩根页，失败时保留原根。 */
  auto AdjustRoot(BPlusTreePage *root, Transaction *transaction) -> bool;
  /** Replace the parent id of a child page; false if the child page cannot be fetched. */
  auto SetParent(page_id_t child_id, page_id_t parent_id, Transaction *transaction, BPlusTreeUndoLog *undo = nullptr)
      -> bool;

  /* Debug Routines for FREE!! */
  void ToGraph(BPlusTreePage *page, BufferPoolManager *bpm, std::ofstream &out) const;

  void ToString(BPlusTreePage *page, BufferPoolManager *bpm) const;

  /** 保护根 ID 和根页 latch 的交接。 */
  mutable std::mutex root_latch_;

  // member variable
  std::string index_name_;
  page_id_t root_page_id_;
  BufferPoolManager *buffer_pool_manager_;
  KeyComparator comparator_;
  int leaf_max_size_;
  int internal_max_size_;
};

}  // namespace bustub
