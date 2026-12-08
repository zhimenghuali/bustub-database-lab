//===----------------------------------------------------------------------===//
//
//                         CMU-DB Project (15-445/645)
//                         ***DO NO SHARE PUBLICLY***
//
// Identification: src/include/index/index_iterator.h
//
// Copyright (c) 2018, Carnegie Mellon University Database Group
//
//===----------------------------------------------------------------------===//
/**
 * index_iterator.h
 * For range scan of b+ tree
 */
#pragma once
#include "buffer/buffer_pool_manager.h"
#include "storage/page/b_plus_tree_leaf_page.h"

namespace bustub {

#define INDEXITERATOR_TYPE IndexIterator<KeyType, ValueType, KeyComparator>

INDEX_TEMPLATE_ARGUMENTS
class IndexIterator {
 public:
  IndexIterator();
  // 接管调用方已经持有的页 pin。
  IndexIterator(BufferPoolManager *bpm, Page *page, int index);
  IndexIterator(const IndexIterator &other);
  IndexIterator(IndexIterator &&other) noexcept;
  auto operator=(const IndexIterator &other) -> IndexIterator &;
  auto operator=(IndexIterator &&other) noexcept -> IndexIterator &;
  ~IndexIterator();

  auto IsEnd() -> bool;

  auto operator*() -> const MappingType &;

  auto operator++() -> IndexIterator &;

  auto operator==(const IndexIterator &itr) const -> bool {
    if (page_id_ == INVALID_PAGE_ID) {
      return itr.page_id_ == INVALID_PAGE_ID;
    }
    return bpm_ == itr.bpm_ && page_id_ == itr.page_id_ && index_ == itr.index_;
  }

  auto operator!=(const IndexIterator &itr) const -> bool { return !(*this == itr); }

 private:
  auto GetPage() -> Page *;
  void ReleasePage();

  BufferPoolManager *bpm_{nullptr};
  Page *page_{nullptr};
  // 取页失败后保留逻辑位置，后续访问可以重新 pin 当前页。
  page_id_t page_id_{INVALID_PAGE_ID};
  int index_{0};
};

}  // namespace bustub
