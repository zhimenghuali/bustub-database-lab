//===----------------------------------------------------------------------===//
//
//                         CMU-DB Project (15-445/645)
//                         ***DO NO SHARE PUBLICLY***
//
// Identification: src/page/b_plus_tree_internal_page.cpp
//
// Copyright (c) 2018, Carnegie Mellon University Database Group
//
//===----------------------------------------------------------------------===//

#include <iostream>
#include <sstream>

#include "common/exception.h"
#include "common/macros.h"
#include "common/rid.h"
#include "storage/page/b_plus_tree_internal_page.h"

namespace bustub {
/*****************************************************************************
 * HELPER METHODS AND UTILITIES
 *****************************************************************************/
/**
 * Init method after creating a new internal page
 * Including set page type, set current size, set page id, set parent id and set max size
 */
INDEX_TEMPLATE_ARGUMENTS
void B_PLUS_TREE_INTERNAL_PAGE_TYPE::Init(page_id_t page_id, page_id_t parent_id, int max_size) {
  SetPageType(IndexPageType::INTERNAL_PAGE);
  SetSize(0);
  SetMaxSize(max_size);
  SetParentPageId(parent_id);
  SetPageId(page_id);
}

/**
 * Helper method to get/set the key associated with input "index"(a.k.a
 * array offset)
 */
INDEX_TEMPLATE_ARGUMENTS
auto B_PLUS_TREE_INTERNAL_PAGE_TYPE::KeyAt(int index) const -> KeyType { return array_[index].first; }

INDEX_TEMPLATE_ARGUMENTS
void B_PLUS_TREE_INTERNAL_PAGE_TYPE::SetKeyAt(int index, const KeyType &key) { array_[index].first = key; }

INDEX_TEMPLATE_ARGUMENTS
auto B_PLUS_TREE_INTERNAL_PAGE_TYPE::ValueAt(int index) const -> ValueType { return array_[index].second; }

INDEX_TEMPLATE_ARGUMENTS
void B_PLUS_TREE_INTERNAL_PAGE_TYPE::SetValueAt(int index, const ValueType &value) { array_[index].second = value; }

INDEX_TEMPLATE_ARGUMENTS
auto B_PLUS_TREE_INTERNAL_PAGE_TYPE::GetItem(int index) const -> const MappingType & { return array_[index]; }

INDEX_TEMPLATE_ARGUMENTS
auto B_PLUS_TREE_INTERNAL_PAGE_TYPE::LookupIndex(const KeyType &key, const KeyComparator &comparator) const -> int {
  // Index 0 holds the sentinel key, so the search starts at 1. We want the last
  // key that is <= the target, i.e. upper_bound(key) - 1.
  int lo = 1;
  int hi = GetSize();
  while (lo < hi) {
    int mid = lo + (hi - lo) / 2;
    if (comparator(key, KeyAt(mid)) < 0) {
      hi = mid;
    } else {
      lo = mid + 1;
    }
  }
  return lo - 1;
}

INDEX_TEMPLATE_ARGUMENTS
auto B_PLUS_TREE_INTERNAL_PAGE_TYPE::Lookup(const KeyType &key, const KeyComparator &comparator) const -> ValueType {
  return ValueAt(LookupIndex(key, comparator));
}

INDEX_TEMPLATE_ARGUMENTS
auto B_PLUS_TREE_INTERNAL_PAGE_TYPE::ValueIndex(const ValueType &value) const -> int {
  for (int i = 0; i < GetSize(); i++) {
    if (ValueAt(i) == value) {
      return i;
    }
  }
  return -1;
}

INDEX_TEMPLATE_ARGUMENTS
auto B_PLUS_TREE_INTERNAL_PAGE_TYPE::InsertNodeAfter(const ValueType &old_value, const KeyType &new_key,
                                                     const ValueType &new_value) -> int {
  int index = ValueIndex(old_value);
  if (index < 0) {
    return -1;
  }
  for (int i = GetSize(); i > index + 1; i--) {
    array_[i] = array_[i - 1];
  }
  array_[index + 1].first = new_key;
  array_[index + 1].second = new_value;
  IncreaseSize(1);
  return index + 1;
}

INDEX_TEMPLATE_ARGUMENTS
void B_PLUS_TREE_INTERNAL_PAGE_TYPE::RemoveAt(int index) {
  for (int i = index; i < GetSize() - 1; i++) {
    array_[i] = array_[i + 1];
  }
  IncreaseSize(-1);
}

INDEX_TEMPLATE_ARGUMENTS
auto B_PLUS_TREE_INTERNAL_PAGE_TYPE::SplitAndInsert(const ValueType &old_value, const KeyType &new_key,
                                                     const ValueType &new_value,
                                                     B_PLUS_TREE_INTERNAL_PAGE_TYPE *recipient) -> KeyType {
  const int insert_index = ValueIndex(old_value) + 1;
  BUSTUB_ASSERT(insert_index > 0, "the split child must be in its parent");
  const int total_size = GetSize() + 1;
  const int left_size = total_size / 2;
  const MappingType entry{new_key, new_value};

  // 先拷贝合并序列的右半段，再移动左半段；满页没有额外的物理槽。
  for (int i = left_size; i < total_size; ++i) {
    const int source_index = i > insert_index ? i - 1 : i;
    recipient->array_[i - left_size] = i == insert_index ? entry : array_[source_index];
  }
  if (insert_index < left_size) {
    for (int i = left_size - 1; i > insert_index; --i) {
      array_[i] = array_[i - 1];
    }
    array_[insert_index] = entry;
  }
  SetSize(left_size);
  recipient->SetSize(total_size - left_size);
  return recipient->KeyAt(0);
}

INDEX_TEMPLATE_ARGUMENTS
void B_PLUS_TREE_INTERNAL_PAGE_TYPE::MoveAllTo(B_PLUS_TREE_INTERNAL_PAGE_TYPE *recipient, const KeyType &middle_key) {
  // `this` is the right sibling; append its children to `recipient` (the left
  // one), pushing the parent's separating key down as the new first key.
  int base = recipient->GetSize();
  int size = GetSize();

  recipient->array_[base].first = middle_key;
  recipient->array_[base].second = ValueAt(0);

  for (int i = 1; i < size; i++) {
    recipient->array_[base + i] = array_[i];
  }
  recipient->SetSize(base + size);
  SetSize(0);
}

INDEX_TEMPLATE_ARGUMENTS
void B_PLUS_TREE_INTERNAL_PAGE_TYPE::MoveFirstToEndOf(B_PLUS_TREE_INTERNAL_PAGE_TYPE *recipient,
                                                      const KeyType &middle_key) {
  // Hand this page's first child over to `recipient`, with `middle_key`
  // becoming the key that separates it from recipient's old first child.
  int rsize = recipient->GetSize();
  recipient->array_[rsize].first = middle_key;
  recipient->array_[rsize].second = ValueAt(0);
  recipient->IncreaseSize(1);
  RemoveAt(0);
}

INDEX_TEMPLATE_ARGUMENTS
void B_PLUS_TREE_INTERNAL_PAGE_TYPE::MoveLastToFrontOf(B_PLUS_TREE_INTERNAL_PAGE_TYPE *recipient,
                                                       const KeyType &middle_key) {
  // Hand this page's last child over to `recipient` as its new first child.
  int rsize = recipient->GetSize();
  for (int i = rsize; i > 0; i--) {
    recipient->array_[i] = recipient->array_[i - 1];
  }
  recipient->array_[0].second = ValueAt(GetSize() - 1);
  // Use a variable index: the flexible array member is declared with length 1,
  // and a literal index here would trip -Warray-bounds.
  int second_index = 1;
  recipient->array_[second_index].first = middle_key;
  recipient->IncreaseSize(1);
  SetSize(GetSize() - 1);
}

template class BPlusTreeInternalPage<GenericKey<4>, page_id_t, GenericComparator<4>>;
template class BPlusTreeInternalPage<GenericKey<8>, page_id_t, GenericComparator<8>>;
template class BPlusTreeInternalPage<GenericKey<16>, page_id_t, GenericComparator<16>>;
template class BPlusTreeInternalPage<GenericKey<32>, page_id_t, GenericComparator<32>>;
template class BPlusTreeInternalPage<GenericKey<64>, page_id_t, GenericComparator<64>>;

}  // namespace bustub
