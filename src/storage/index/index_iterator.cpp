/**
 * index_iterator.cpp
 */
#include "storage/index/index_iterator.h"

#include <utility>

#include "common/exception.h"

namespace bustub {

/*
 * NOTE: you can change the destructor/constructor method here
 * set your own input parameters
 */
INDEX_TEMPLATE_ARGUMENTS
INDEXITERATOR_TYPE::IndexIterator() = default;

INDEX_TEMPLATE_ARGUMENTS
INDEXITERATOR_TYPE::IndexIterator(BufferPoolManager *bpm, Page *page, int index)
    : bpm_(bpm), page_(page), page_id_(page == nullptr ? INVALID_PAGE_ID : page->GetPageId()), index_(index) {}

INDEX_TEMPLATE_ARGUMENTS
INDEXITERATOR_TYPE::IndexIterator(const IndexIterator &other)
    : bpm_(other.bpm_),
      page_(other.page_ == nullptr ? nullptr : bpm_->FetchPage(other.page_id_)),
      page_id_(other.page_id_),
      index_(other.index_) {}

INDEX_TEMPLATE_ARGUMENTS
INDEXITERATOR_TYPE::IndexIterator(IndexIterator &&other) noexcept
    : bpm_(other.bpm_),
      page_(std::exchange(other.page_, nullptr)),
      page_id_(std::exchange(other.page_id_, INVALID_PAGE_ID)),
      index_(other.index_) {}

INDEX_TEMPLATE_ARGUMENTS
auto INDEXITERATOR_TYPE::operator=(const IndexIterator &other) -> IndexIterator & {
  if (this != &other) {
    *this = IndexIterator(other);
  }
  return *this;
}

INDEX_TEMPLATE_ARGUMENTS
auto INDEXITERATOR_TYPE::operator=(IndexIterator &&other) noexcept -> IndexIterator & {
  if (this != &other) {
    ReleasePage();
    bpm_ = other.bpm_;
    page_ = std::exchange(other.page_, nullptr);
    page_id_ = std::exchange(other.page_id_, INVALID_PAGE_ID);
    index_ = other.index_;
  }
  return *this;
}

INDEX_TEMPLATE_ARGUMENTS
INDEXITERATOR_TYPE::~IndexIterator() { ReleasePage(); }

INDEX_TEMPLATE_ARGUMENTS
auto INDEXITERATOR_TYPE::GetPage() -> Page * {
  if (page_ == nullptr) {
    page_ = bpm_->FetchPage(page_id_);
    if (page_ == nullptr) {
      throw Exception(ExceptionType::OUT_OF_MEMORY, "B+ tree iterator could not fetch the current leaf");
    }
  }
  return page_;
}

INDEX_TEMPLATE_ARGUMENTS
void INDEXITERATOR_TYPE::ReleasePage() {
  if (page_ != nullptr) {
    bpm_->UnpinPage(page_id_, false);
    page_ = nullptr;
  }
}

INDEX_TEMPLATE_ARGUMENTS
auto INDEXITERATOR_TYPE::IsEnd() -> bool { return page_id_ == INVALID_PAGE_ID; }

INDEX_TEMPLATE_ARGUMENTS
auto INDEXITERATOR_TYPE::operator*() -> const MappingType & {
  auto *leaf = reinterpret_cast<BPlusTreeLeafPage<KeyType, ValueType, KeyComparator> *>(GetPage()->GetData());
  return leaf->GetItem(index_);
}

INDEX_TEMPLATE_ARGUMENTS
auto INDEXITERATOR_TYPE::operator++() -> INDEXITERATOR_TYPE & {
  if (IsEnd()) {
    return *this;
  }

  auto *leaf = reinterpret_cast<BPlusTreeLeafPage<KeyType, ValueType, KeyComparator> *>(GetPage()->GetData());
  if (index_ + 1 < leaf->GetSize()) {
    ++index_;
    return *this;
  }

  const page_id_t next_page_id = leaf->GetNextPageId();
  // 先释放当前 pin，让下一叶可以复用该帧。
  ReleasePage();
  if (next_page_id != INVALID_PAGE_ID) {
    page_ = bpm_->FetchPage(next_page_id);
    if (page_ == nullptr) {
      throw Exception(ExceptionType::OUT_OF_MEMORY, "B+ tree iterator could not fetch the next leaf");
    }
  }
  page_id_ = next_page_id;
  index_ = 0;
  return *this;
}

template class IndexIterator<GenericKey<4>, RID, GenericComparator<4>>;

template class IndexIterator<GenericKey<8>, RID, GenericComparator<8>>;

template class IndexIterator<GenericKey<16>, RID, GenericComparator<16>>;

template class IndexIterator<GenericKey<32>, RID, GenericComparator<32>>;

template class IndexIterator<GenericKey<64>, RID, GenericComparator<64>>;

}  // namespace bustub
