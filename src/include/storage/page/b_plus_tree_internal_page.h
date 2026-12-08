//===----------------------------------------------------------------------===//
//
//                         CMU-DB Project (15-445/645)
//                         ***DO NO SHARE PUBLICLY***
//
// Identification: src/include/page/b_plus_tree_internal_page.h
//
// Copyright (c) 2018, Carnegie Mellon University Database Group
//
//===----------------------------------------------------------------------===//
#pragma once

#include <queue>

#include "storage/page/b_plus_tree_page.h"

namespace bustub {

#define B_PLUS_TREE_INTERNAL_PAGE_TYPE BPlusTreeInternalPage<KeyType, ValueType, KeyComparator>
#define INTERNAL_PAGE_HEADER_SIZE 24
#define INTERNAL_PAGE_SIZE ((BUSTUB_PAGE_SIZE - INTERNAL_PAGE_HEADER_SIZE) / (sizeof(MappingType)))
/**
 * Store n indexed keys and n+1 child pointers (page_id) within internal page.
 * Pointer PAGE_ID(i) points to a subtree in which all keys K satisfy:
 * K(i) <= K < K(i+1).
 * NOTE: since the number of keys does not equal to number of child pointers,
 * the first key always remains invalid. That is to say, any search/lookup
 * should ignore the first key.
 *
 * Internal page format (keys are stored in increasing order):
 *  --------------------------------------------------------------------------
 * | HEADER | KEY(1)+PAGE_ID(1) | KEY(2)+PAGE_ID(2) | ... | KEY(n)+PAGE_ID(n) |
 *  --------------------------------------------------------------------------
 */
INDEX_TEMPLATE_ARGUMENTS
class BPlusTreeInternalPage : public BPlusTreePage {
 public:
  // must call initialize method after "create" a new node
  void Init(page_id_t page_id, page_id_t parent_id = INVALID_PAGE_ID, int max_size = INTERNAL_PAGE_SIZE);

  auto KeyAt(int index) const -> KeyType;
  void SetKeyAt(int index, const KeyType &key);
  auto ValueAt(int index) const -> ValueType;
  void SetValueAt(int index, const ValueType &value);
  auto GetItem(int index) const -> const MappingType &;

  /** @return the child page id that `key` should descend to. */
  auto Lookup(const KeyType &key, const KeyComparator &comparator) const -> ValueType;
  /** @return the index of the child pointer equal to `key` (uses index 0 sentinel key too). */
  auto LookupIndex(const KeyType &key, const KeyComparator &comparator) const -> int;
  /** @return the index of the child pointer whose value equals `value`, or -1. */
  auto ValueIndex(const ValueType &value) const -> int;

  /** Insert (key, value) right after the entry holding `old_value`; returns the new key index. */
  auto InsertNodeAfter(const ValueType &old_value, const KeyType &new_key, const ValueType &new_value) -> int;
  void RemoveAt(int index);

  /** 分裂满页并插入一条下层分隔项，返回要上推的分隔键。 */
  auto SplitAndInsert(const ValueType &old_value, const KeyType &new_key, const ValueType &new_value,
                      BPlusTreeInternalPage *recipient) -> KeyType;
  /** Move every entry into `recipient`; `middle_key` becomes the key of recipient's first entry. */
  void MoveAllTo(BPlusTreeInternalPage *recipient, const KeyType &middle_key);
  /** Move this page's first child to the end of `recipient`, pushing `middle_key` up. */
  void MoveFirstToEndOf(BPlusTreeInternalPage *recipient, const KeyType &middle_key);
  /** Move this page's last child to the front of `recipient`, pushing `middle_key` up. */
  void MoveLastToFrontOf(BPlusTreeInternalPage *recipient, const KeyType &middle_key);

 private:
  // Flexible array member for page data.
  MappingType array_[1];
};
}  // namespace bustub
