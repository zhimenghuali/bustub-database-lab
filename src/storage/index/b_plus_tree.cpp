#include <algorithm>
#include <array>
#include <cstring>
#include <deque>
#include <iostream>
#include <memory>
#include <new>
#include <string>
#include <vector>

#include "buffer/buffer_pool_manager_instance.h"
#include "common/exception.h"
#include "common/logger.h"
#include "common/macros.h"
#include "common/rid.h"
#include "storage/index/b_plus_tree.h"
#include "storage/page/header_page.h"

namespace bustub {

class BPlusTreeUndoLog {
 public:
  explicit BPlusTreeUndoLog(BufferPoolManager *buffer) : buffer_(dynamic_cast<BufferPoolManagerInstance *>(buffer)) {}

  auto Reserve(size_t count, bool restores_unpinned_pages) -> bool {
    if (restores_unpinned_pages && buffer_ == nullptr) {
      return false;
    }
    try {
      images_.reserve(count);
    } catch (const std::bad_alloc &) {
      return false;
    }
    return true;
  }

  void Remember(Page *page) {
    BUSTUB_ASSERT(images_.size() < images_.capacity(), "page images must be reserved before editing the tree");
    images_.emplace_back(page);
  }

  void Restore(const std::deque<Page *> &latched_pages) const {
    // 上层页的写 latch 继续保护修改范围。按倒序恢复，兼容同一页被修改多次。
    for (auto image = images_.rbegin(); image != images_.rend(); ++image) {
      auto latched = std::find_if(latched_pages.begin(), latched_pages.end(),
                                  [&image](Page *page) { return page->GetPageId() == image->id; });
      if (latched != latched_pages.end()) {
        std::memcpy((*latched)->GetData(), image->data.data(), BUSTUB_PAGE_SIZE);
      } else {
        BUSTUB_ASSERT(buffer_ != nullptr, "restoring an unpinned page requires buffer pool support");
        buffer_->RestorePageImage(image->id, image->data.data());
      }
    }
  }

 private:
  struct PageImage {
    explicit PageImage(Page *page) : id(page->GetPageId()) {
      std::memcpy(data.data(), page->GetData(), BUSTUB_PAGE_SIZE);
    }
    page_id_t id;
    std::array<char, BUSTUB_PAGE_SIZE> data;
  };

  BufferPoolManagerInstance *buffer_;
  std::vector<PageImage> images_;
};

namespace {
auto FetchScanPage(BufferPoolManager *buffer, page_id_t page_id) -> Page * {
  if (page_id < 0) {
    throw Exception("B+ tree scan encountered an invalid page id");
  }
  Page *page = buffer->FetchPage(page_id);
  if (page == nullptr) {
    throw Exception(ExceptionType::OUT_OF_MEMORY, "B+ tree scan could not fetch a page");
  }
  return page;
}
}  // namespace

INDEX_TEMPLATE_ARGUMENTS
BPLUSTREE_TYPE::BPlusTree(std::string name, BufferPoolManager *buffer_pool_manager, const KeyComparator &comparator,
                          int leaf_max_size, int internal_max_size)
    : index_name_(std::move(name)),
      root_page_id_(INVALID_PAGE_ID),
      buffer_pool_manager_(buffer_pool_manager),
      comparator_(comparator),
      leaf_max_size_(leaf_max_size),
      internal_max_size_(internal_max_size) {}

/*
 * Helper function to decide whether current b+tree is empty
 */
INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::IsEmpty() const -> bool {
  std::scoped_lock<std::mutex> lock(root_latch_);
  return root_page_id_ == INVALID_PAGE_ID;
}

/*****************************************************************************
 * SEARCH
 *****************************************************************************/
/*
 * Return the only value that associated with input key
 * This method is used for point query
 * @return : true means key exists
 */
INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::GetValue(const KeyType &key, std::vector<ValueType> *result, Transaction *transaction) -> bool {
  std::unique_ptr<Transaction> local_txn;
  Transaction *txn = transaction;
  if (txn == nullptr) {
    local_txn = std::make_unique<Transaction>(0);
    txn = local_txn.get();
  }

  std::unique_lock<std::mutex> root_lock(root_latch_);
  const bool has_root = root_page_id_ != INVALID_PAGE_ID;
  Page *leaf_page = FindLeafPage(key, Operation::READ, txn, root_lock);
  if (leaf_page == nullptr) {
    UnlockAndUnpinAll(txn, Operation::READ);
    if (has_root) {
      throw Exception(ExceptionType::OUT_OF_MEMORY, "B+ tree lookup could not fetch a page");
    }
    return false;
  }

  auto *leaf = reinterpret_cast<LeafPage *>(leaf_page->GetData());
  int index = leaf->Lookup(key, comparator_);
  bool found = index >= 0;
  if (found) {
    result->push_back(leaf->ValueAt(index));
  }

  UnlockAndUnpinAll(txn, Operation::READ);
  return found;
}

/*****************************************************************************
 * INSERTION
 *****************************************************************************/
INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::NeedsSplitOnInsert(const BPlusTreePage *node) const -> bool {
  return node->GetSize() + (node->IsLeafPage() ? 1 : 0) >= node->GetMaxSize();
}

/*
 * Insert constant key & value pair into b+ tree
 * if current tree is empty, start new tree, update root page id and insert
 * entry, otherwise insert into leaf page.
 * @return: true if inserted, false for a duplicate or unavailable pages before modifying the tree.
 */
INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::Insert(const KeyType &key, const ValueType &value, Transaction *transaction) -> bool {
  std::unique_ptr<Transaction> local_txn;
  Transaction *txn = transaction;
  if (txn == nullptr) {
    local_txn = std::make_unique<Transaction>(0);
    txn = local_txn.get();
  }

  std::unique_lock<std::mutex> root_lock(root_latch_);
  if (root_page_id_ == INVALID_PAGE_ID) {
    Page *header_page = buffer_pool_manager_->FetchPage(HEADER_PAGE_ID);
    if (header_page == nullptr) {
      return false;
    }
    page_id_t root_id = INVALID_PAGE_ID;
    Page *root_page = buffer_pool_manager_->NewPage(&root_id);
    if (root_page == nullptr) {
      buffer_pool_manager_->UnpinPage(HEADER_PAGE_ID, false);
      return false;
    }
    auto *leaf = reinterpret_cast<LeafPage *>(root_page->GetData());
    leaf->Init(root_id, INVALID_PAGE_ID, leaf_max_size_);
    leaf->Insert(key, value, comparator_);
    root_page_id_ = root_id;
    UpdateRootPageId(header_page);
    buffer_pool_manager_->UnpinPage(HEADER_PAGE_ID, true);
    buffer_pool_manager_->UnpinPage(root_id, true);
    return true;
  }

  Page *leaf_page = FindLeafPage(key, Operation::INSERT, txn, root_lock);
  if (leaf_page == nullptr) {
    UnlockAndUnpinAll(txn, Operation::INSERT, false);
    return false;
  }

  auto *leaf = reinterpret_cast<LeafPage *>(leaf_page->GetData());
  if (leaf->Lookup(key, comparator_) >= 0) {
    UnlockAndUnpinAll(txn, Operation::INSERT, false);
    return false;
  }

  if (!NeedsSplitOnInsert(leaf)) {
    const bool inserted = leaf->Insert(key, value, comparator_);
    UnlockAndUnpinAll(txn, Operation::INSERT, inserted);
    return inserted;
  }

  // 沿持有的 latch 链预留分裂所需的新页，分配失败时原树仍完整。
  size_t pages_needed = 0;
  bool grows_root = false;
  const auto &path = *txn->GetPageSet();
  for (auto it = path.rbegin(); it != path.rend(); ++it) {
    const auto *node = reinterpret_cast<const BPlusTreePage *>((*it)->GetData());
    if (!NeedsSplitOnInsert(node)) {
      break;
    }
    ++pages_needed;
    if (node->IsRootPage()) {
      ++pages_needed;
      grows_root = true;
    }
  }
  // 每次内部页分裂会修改原页及至多半页孩子，预先为回滚保留镜像空间。
  const size_t internal_splits = pages_needed - (grows_root ? 2 : 1);
  BPlusTreeUndoLog undo(buffer_pool_manager_);
  if (internal_splits != 0 && !undo.Reserve(1 + internal_splits * (1 + internal_max_size_ / 2 + 1), true)) {
    UnlockAndUnpinAll(txn, Operation::INSERT, false);
    return false;
  }
  std::vector<SplitPage> split_pages;
  try {
    split_pages.reserve(pages_needed);
  } catch (const std::bad_alloc &) {
    UnlockAndUnpinAll(txn, Operation::INSERT, false);
    return false;
  }
  Page *header_page = grows_root ? buffer_pool_manager_->FetchPage(HEADER_PAGE_ID) : nullptr;
  if (grows_root && header_page == nullptr) {
    UnlockAndUnpinAll(txn, Operation::INSERT, false);
    return false;
  }
  for (size_t i = 0; i < pages_needed; ++i) {
    page_id_t page_id = INVALID_PAGE_ID;
    Page *page = buffer_pool_manager_->NewPage(&page_id);
    if (page == nullptr) {
      for (const auto &reserved : split_pages) {
        buffer_pool_manager_->UnpinPage(reserved.id, false);
        buffer_pool_manager_->DeletePage(reserved.id);
      }
      if (header_page != nullptr) {
        buffer_pool_manager_->UnpinPage(HEADER_PAGE_ID, false);
      }
      UnlockAndUnpinAll(txn, Operation::INSERT, false);
      return false;
    }
    split_pages.push_back({page_id, page});
  }

  if (internal_splits != 0) {
    undo.Remember(leaf_page);
  }
  const bool already_full = leaf->GetSize() == leaf->GetMaxSize();
  if (!already_full) {
    leaf->Insert(key, value, comparator_);
  }
  Page *new_leaf_page = split_pages.front().page;
  const auto new_leaf_id = new_leaf_page->GetPageId();
  auto *new_leaf = reinterpret_cast<LeafPage *>(new_leaf_page->GetData());
  new_leaf->Init(new_leaf_id, leaf->GetParentPageId(), leaf_max_size_);
  leaf->MoveHalfTo(new_leaf);
  new_leaf->SetNextPageId(leaf->GetNextPageId());
  leaf->SetNextPageId(new_leaf_id);
  const KeyType up_key = new_leaf->KeyAt(0);
  if (already_full) {
    auto *target = comparator_(key, up_key) < 0 ? leaf : new_leaf;
    target->Insert(key, value, comparator_);
  }
  const bool linked = InsertIntoParent(leaf_page, up_key, txn, split_pages.begin(), header_page, undo);
  if (!linked) {
    undo.Restore(path);
  }
  for (const auto &reserved : split_pages) {
    if (reserved.page != nullptr) {
      buffer_pool_manager_->UnpinPage(reserved.id, linked);
    }
    if (!linked) {
      buffer_pool_manager_->DeletePage(reserved.id);
    }
  }
  if (header_page != nullptr) {
    buffer_pool_manager_->UnpinPage(HEADER_PAGE_ID, linked);
  }
  UnlockAndUnpinAll(txn, Operation::INSERT);
  if (!linked) {
    throw Exception(ExceptionType::OUT_OF_MEMORY, "B+ tree split could not update a moved child's parent");
  }
  return true;
}

/*****************************************************************************
 * REMOVE
 *****************************************************************************/
/*
 * Delete key & value pair associated with input key
 * If current tree is empty, return immediately.
 * If not, User needs to first find the right leaf page as deletion target, then
 * delete entry from leaf page. Remember to deal with redistribute or merge if
 * necessary.
 */
INDEX_TEMPLATE_ARGUMENTS
void BPLUSTREE_TYPE::Remove(const KeyType &key, Transaction *transaction) {
  std::unique_ptr<Transaction> local_txn;
  Transaction *txn = transaction;
  if (txn == nullptr) {
    local_txn = std::make_unique<Transaction>(0);
    txn = local_txn.get();
  }

  std::unique_lock<std::mutex> root_lock(root_latch_);
  const bool has_root = root_page_id_ != INVALID_PAGE_ID;
  Page *leaf_page = FindLeafPage(key, Operation::DELETE, txn, root_lock);
  if (leaf_page == nullptr) {
    UnlockAndUnpinAll(txn, Operation::DELETE, false);
    if (has_root) {
      throw Exception(ExceptionType::OUT_OF_MEMORY, "B+ tree deletion could not fetch a page");
    }
    return;
  }

  auto *leaf = reinterpret_cast<LeafPage *>(leaf_page->GetData());
  int index = leaf->Lookup(key, comparator_);
  if (index < 0) {
    UnlockAndUnpinAll(txn, Operation::DELETE, false);
    return;
  }

  if (leaf->GetSize() > leaf->GetMinSize()) {
    leaf->RemoveAt(index);
  } else {
    const auto &path = *txn->GetPageSet();
    const size_t levels = path.size();
    const size_t internal_levels = levels > 2 ? levels - 2 : 0;
    // 各层保存父页和两个兄弟页，内部合并还需保存被搬迁的孩子。
    const size_t image_count = 1 + 3 * (levels - 1) + internal_levels * ((internal_max_size_ + 1) / 2);
    BPlusTreeUndoLog undo(buffer_pool_manager_);
    if (!undo.Reserve(image_count, internal_levels != 0)) {
      UnlockAndUnpinAll(txn, Operation::DELETE, false);
      throw Exception(ExceptionType::OUT_OF_MEMORY, "B+ tree deletion could not reserve rollback images");
    }
    undo.Remember(leaf_page);
    leaf->RemoveAt(index);
    if (!CoalesceOrRedistribute(leaf, txn, undo)) {
      undo.Restore(path);
      txn->GetDeletedPageSet()->clear();
      UnlockAndUnpinAll(txn, Operation::DELETE);
      throw Exception(ExceptionType::OUT_OF_MEMORY, "B+ tree deletion could not rebalance the tree");
    }
  }

  UnlockAndUnpinAll(txn, Operation::DELETE);

  // Physically drop the pages whose contents were merged away.
  for (page_id_t page_id : *txn->GetDeletedPageSet()) {
    buffer_pool_manager_->DeletePage(page_id);
  }
  txn->GetDeletedPageSet()->clear();
}

/*****************************************************************************
 * INDEX ITERATOR
 *****************************************************************************/
/*
 * Input parameter is void, find the leftmost leaf page first, then construct
 * index iterator
 * @return : index iterator
 */
INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::Begin() -> INDEXITERATOR_TYPE {
  page_id_t page_id = GetRootPageId();
  if (page_id == INVALID_PAGE_ID) {
    return INDEXITERATOR_TYPE();
  }

  Page *page = FetchScanPage(buffer_pool_manager_, page_id);
  auto *node = reinterpret_cast<BPlusTreePage *>(page->GetData());
  while (!node->IsLeafPage()) {
    auto *internal = reinterpret_cast<InternalPage *>(node);
    page_id_t child_id = internal->ValueAt(0);
    buffer_pool_manager_->UnpinPage(page_id, false);
    page_id = child_id;
    page = FetchScanPage(buffer_pool_manager_, page_id);
    node = reinterpret_cast<BPlusTreePage *>(page->GetData());
  }

  return INDEXITERATOR_TYPE(buffer_pool_manager_, page, 0);
}

/*
 * Input parameter is low key, find the leaf page that contains the input key
 * first, then construct index iterator
 * @return : index iterator
 */
INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::Begin(const KeyType &key) -> INDEXITERATOR_TYPE {
  page_id_t page_id = GetRootPageId();
  if (page_id == INVALID_PAGE_ID) {
    return INDEXITERATOR_TYPE();
  }

  Page *page = FetchScanPage(buffer_pool_manager_, page_id);
  auto *node = reinterpret_cast<BPlusTreePage *>(page->GetData());
  while (!node->IsLeafPage()) {
    auto *internal = reinterpret_cast<InternalPage *>(node);
    page_id_t child_id = internal->Lookup(key, comparator_);
    buffer_pool_manager_->UnpinPage(page_id, false);
    page_id = child_id;
    page = FetchScanPage(buffer_pool_manager_, page_id);
    node = reinterpret_cast<BPlusTreePage *>(page->GetData());
  }

  auto *leaf = reinterpret_cast<LeafPage *>(node);
  int index = leaf->LowerBound(key, comparator_);
  if (index >= leaf->GetSize()) {
    page_id_t next_id = leaf->GetNextPageId();
    buffer_pool_manager_->UnpinPage(page_id, false);
    if (next_id == INVALID_PAGE_ID) {
      return INDEXITERATOR_TYPE();
    }
    return INDEXITERATOR_TYPE(buffer_pool_manager_, FetchScanPage(buffer_pool_manager_, next_id), 0);
  }

  return INDEXITERATOR_TYPE(buffer_pool_manager_, page, index);
}

/*
 * Input parameter is void, construct an index iterator representing the end
 * of the key/value pair in the leaf node
 * @return : index iterator
 */
INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::End() -> INDEXITERATOR_TYPE { return INDEXITERATOR_TYPE(); }

/**
 * @return Page id of the root of this tree
 */
INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::GetRootPageId() -> page_id_t {
  std::scoped_lock<std::mutex> lock(root_latch_);
  return root_page_id_;
}

/*****************************************************************************
 * UTILITIES AND DEBUG
 *****************************************************************************/

/**
 * Walk down from the root, latching pages with the crab protocol. Returns the
 * leaf page with its latch held (and every still-held ancestor latched too).
 * The caller is responsible for releasing them through UnlockAndUnpinAll().
 */
INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::FindLeafPage(const KeyType &key, Operation op, Transaction *transaction,
                                  std::unique_lock<std::mutex> &root_lock) -> Page * {
  if (root_page_id_ == INVALID_PAGE_ID) {
    return nullptr;
  }
  // 先获取根 ID 的 latch，再获取根页 latch，保证根页在交接期间仍有效。
  Page *page = buffer_pool_manager_->FetchPage(root_page_id_);
  if (page == nullptr) {
    return nullptr;
  }
  if (op == Operation::READ) {
    page->RLatch();
    root_lock.unlock();
  } else {
    page->WLatch();
  }
  transaction->AddIntoPageSet(page);

  auto *node = reinterpret_cast<BPlusTreePage *>(page->GetData());
  while (!node->IsLeafPage()) {
    auto *internal = reinterpret_cast<InternalPage *>(node);
    Page *child_page = buffer_pool_manager_->FetchPage(internal->Lookup(key, comparator_));
    if (child_page == nullptr) {
      return nullptr;
    }
    if (op == Operation::READ) {
      child_page->RLatch();
    } else {
      child_page->WLatch();
    }
    auto *child = reinterpret_cast<BPlusTreePage *>(child_page->GetData());
    bool safe;
    if (op == Operation::READ) {
      safe = true;
    } else if (op == Operation::INSERT) {
      safe = !NeedsSplitOnInsert(child);
    } else {
      safe = child->GetSize() > child->GetMinSize();
    }
    if (safe) {
      UnlockAndUnpinAll(transaction, op, false);
      if (root_lock.owns_lock()) {
        root_lock.unlock();
      }
    }
    transaction->AddIntoPageSet(child_page);
    page = child_page;
    node = child;
  }
  return page;
}

INDEX_TEMPLATE_ARGUMENTS
void BPLUSTREE_TYPE::UnlockAndUnpinAll(Transaction *transaction, Operation op, bool is_dirty) {
  for (Page *page : *transaction->GetPageSet()) {
    if (op == Operation::READ) {
      page->RUnlatch();
    } else {
      page->WUnlatch();
    }
    buffer_pool_manager_->UnpinPage(page->GetPageId(), is_dirty && op != Operation::READ);
  }
  transaction->GetPageSet()->clear();
}

INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::FindLatchedPage(Transaction *transaction, page_id_t page_id) -> Page * {
  for (Page *page : *transaction->GetPageSet()) {
    if (page->GetPageId() == page_id) {
      return page;
    }
  }
  return nullptr;
}

INDEX_TEMPLATE_ARGUMENTS
void BPLUSTREE_TYPE::ReleaseWritePage(Transaction *transaction) {
  auto &path = *transaction->GetPageSet();
  Page *page = path.back();
  const auto page_id = page->GetPageId();
  path.pop_back();
  page->WUnlatch();
  buffer_pool_manager_->UnpinPage(page_id, true);
}

INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::InsertIntoParent(Page *old_page, const KeyType &key, Transaction *transaction,
                                     typename std::vector<SplitPage>::iterator right_page, Page *header_page,
                                     BPlusTreeUndoLog &undo) -> bool {
  auto *old_node = reinterpret_cast<BPlusTreePage *>(old_page->GetData());
  auto *new_node = reinterpret_cast<BPlusTreePage *>(right_page->page->GetData());
  const auto old_id = old_node->GetPageId();
  const auto new_id = right_page->id;
  if (old_node->IsRootPage()) {
    Page *root_page = (right_page + 1)->page;
    const auto root_id = root_page->GetPageId();
    auto *root = reinterpret_cast<InternalPage *>(root_page->GetData());
    root->Init(root_id, INVALID_PAGE_ID, internal_max_size_);
    root->SetValueAt(0, old_id);
    root->SetKeyAt(1, key);
    root->SetValueAt(1, new_id);
    root->SetSize(2);
    old_node->SetParentPageId(root_id);
    new_node->SetParentPageId(root_id);

    root_page_id_ = root_id;
    UpdateRootPageId(header_page);
    return true;
  }

  const auto parent_id = old_node->GetParentPageId();
  Page *parent_page = FindLatchedPage(transaction, parent_id);
  BUSTUB_ASSERT(parent_page != nullptr, "a splitting page's parent must be latched");
  auto *parent = reinterpret_cast<InternalPage *>(parent_page->GetData());
  if (!NeedsSplitOnInsert(parent)) {
    parent->InsertNodeAfter(old_id, key, new_id);
    return true;
  }

  Page *new_parent_page = (right_page + 1)->page;
  const auto new_parent_id = new_parent_page->GetPageId();
  auto *new_parent = reinterpret_cast<InternalPage *>(new_parent_page->GetData());
  new_parent->Init(new_parent_id, parent->GetParentPageId(), internal_max_size_);
  undo.Remember(parent_page);
  const KeyType up_key = parent->SplitAndInsert(old_id, key, new_id, new_parent);

  // 父页仍持有写 latch，新的父页尚未发布。释放下层页后，逐个获取搬迁的子页。
  BUSTUB_ASSERT(transaction->GetPageSet()->back() == old_page, "the split must advance up the latch path");
  ReleaseWritePage(transaction);
  buffer_pool_manager_->UnpinPage(new_id, true);
  right_page->page = nullptr;
  for (int i = 0; i < new_parent->GetSize(); ++i) {
    const auto child_id = new_parent->ValueAt(i);
    if (!SetParent(child_id, new_parent_id, transaction, child_id == new_id ? nullptr : &undo)) {
      return false;
    }
  }
  return InsertIntoParent(parent_page, up_key, transaction, right_page + 1, header_page, undo);
}

INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::CoalesceOrRedistribute(BPlusTreePage *node, Transaction *transaction,
                                              BPlusTreeUndoLog &undo) -> bool {
  if (node->IsRootPage()) {
    return AdjustRoot(node, transaction);
  }

  Page *parent_page = FindLatchedPage(transaction, node->GetParentPageId());
  BUSTUB_ASSERT(parent_page != nullptr, "an underflowed page's parent must be latched");
  auto *parent = reinterpret_cast<InternalPage *>(parent_page->GetData());
  const int index = parent->ValueIndex(node->GetPageId());
  BUSTUB_ASSERT(index >= 0, "the underflowed node is not a child of its recorded parent");
  if (parent->GetSize() == 1) {
    return parent->IsRootPage() && AdjustRoot(parent, transaction);
  }

  const bool neighbor_is_left = index > 0;
  const int neighbor_index = neighbor_is_left ? index - 1 : index + 1;
  const int right_index = neighbor_is_left ? index : neighbor_index;
  const auto neighbor_id = parent->ValueAt(neighbor_index);
  Page *neighbor_page = buffer_pool_manager_->FetchPage(neighbor_id);
  if (neighbor_page == nullptr) {
    return false;
  }
  neighbor_page->WLatch();
  auto *neighbor = reinterpret_cast<BPlusTreePage *>(neighbor_page->GetData());
  auto *left = neighbor_is_left ? neighbor : node;
  auto *right = neighbor_is_left ? node : neighbor;
  const bool can_borrow = neighbor->GetSize() > neighbor->GetMinSize();
  undo.Remember(parent_page);
  undo.Remember(neighbor_page);
  Page *node_page = FindLatchedPage(transaction, node->GetPageId());
  BUSTUB_ASSERT(node_page != nullptr, "an underflowed node must be latched");
  undo.Remember(node_page);
  const bool rebalanced =
      can_borrow ? Redistribute(left, right, parent, right_index, neighbor_is_left, transaction, undo)
                 : Coalesce(left, right, parent, right_index, transaction, undo);
  neighbor_page->WUnlatch();
  buffer_pool_manager_->UnpinPage(neighbor_id, true);
  if (!rebalanced) {
    return false;
  }

  // 上层合并可能移动这两个兄弟页。保留父页 latch，释放已处理的下层页。
  if (!can_borrow && parent->GetSize() < parent->GetMinSize()) {
    ReleaseWritePage(transaction);
    if (parent->IsRootPage()) {
      // 删除已完成。单孩子根仍能正确路由，可在帧可用后再收缩。
      AdjustRoot(parent, transaction);
      return true;
    }
    return CoalesceOrRedistribute(parent, transaction, undo);
  }
  return true;
}

INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::Redistribute(BPlusTreePage *left, BPlusTreePage *right, InternalPage *parent, int right_index,
                                  bool borrow_from_left, Transaction *transaction, BPlusTreeUndoLog &undo) -> bool {
  if (left->IsLeafPage()) {
    auto *left_leaf = reinterpret_cast<LeafPage *>(left);
    auto *right_leaf = reinterpret_cast<LeafPage *>(right);
    if (borrow_from_left) {
      left_leaf->MoveLastToFrontOf(right_leaf);
    } else {
      right_leaf->MoveFirstToEndOf(left_leaf);
    }
    parent->SetKeyAt(right_index, right_leaf->KeyAt(0));
    return true;
  }

  auto *left_internal = reinterpret_cast<InternalPage *>(left);
  auto *right_internal = reinterpret_cast<InternalPage *>(right);
  const KeyType middle_key = parent->KeyAt(right_index);
  if (borrow_from_left) {
    const int last = left_internal->GetSize() - 1;
    if (!SetParent(left_internal->ValueAt(last), right->GetPageId(), transaction, &undo)) {
      return false;
    }
    parent->SetKeyAt(right_index, left_internal->KeyAt(last));
    left_internal->MoveLastToFrontOf(right_internal, middle_key);
  } else {
    if (!SetParent(right_internal->ValueAt(0), left->GetPageId(), transaction, &undo)) {
      return false;
    }
    parent->SetKeyAt(right_index, right_internal->KeyAt(1));
    right_internal->MoveFirstToEndOf(left_internal, middle_key);
  }
  return true;
}

INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::Coalesce(BPlusTreePage *left, BPlusTreePage *right, InternalPage *parent, int right_index,
                              Transaction *transaction, BPlusTreeUndoLog &undo) -> bool {
  if (left->IsLeafPage()) {
    auto *left_leaf = reinterpret_cast<LeafPage *>(left);
    auto *right_leaf = reinterpret_cast<LeafPage *>(right);
    right_leaf->MoveAllTo(left_leaf);
    left_leaf->SetNextPageId(right_leaf->GetNextPageId());
  } else {
    auto *left_internal = reinterpret_cast<InternalPage *>(left);
    auto *right_internal = reinterpret_cast<InternalPage *>(right);
    for (int i = 0; i < right_internal->GetSize(); ++i) {
      if (!SetParent(right_internal->ValueAt(i), left->GetPageId(), transaction, &undo)) {
        return false;
      }
    }
    right_internal->MoveAllTo(left_internal, parent->KeyAt(right_index));
  }
  parent->RemoveAt(right_index);
  transaction->AddIntoDeletedPageSet(right->GetPageId());
  return true;
}

INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::SetParent(page_id_t child_id, page_id_t parent_id, Transaction *transaction,
                             BPlusTreeUndoLog *undo) -> bool {
  Page *child = FindLatchedPage(transaction, child_id);
  if (child != nullptr) {
    if (undo != nullptr) {
      undo->Remember(child);
    }
    reinterpret_cast<BPlusTreePage *>(child->GetData())->SetParentPageId(parent_id);
    return true;
  }

  child = buffer_pool_manager_->FetchPage(child_id);
  if (child == nullptr) {
    return false;
  }
  child->WLatch();
  if (undo != nullptr) {
    undo->Remember(child);
  }
  reinterpret_cast<BPlusTreePage *>(child->GetData())->SetParentPageId(parent_id);
  child->WUnlatch();
  buffer_pool_manager_->UnpinPage(child_id, true);
  return true;
}

INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::AdjustRoot(BPlusTreePage *root, Transaction *transaction) -> bool {
  if (root->GetSize() != root->GetMinSize() - 1) {
    return true;
  }
  Page *header_page = buffer_pool_manager_->FetchPage(HEADER_PAGE_ID);
  if (header_page == nullptr) {
    return false;
  }

  page_id_t replacement = INVALID_PAGE_ID;
  if (!root->IsLeafPage()) {
    const auto child_id = reinterpret_cast<const InternalPage *>(root)->ValueAt(0);
    Page *child_page = FindLatchedPage(transaction, child_id);
    const auto *child =
        child_page == nullptr ? nullptr : reinterpret_cast<const BPlusTreePage *>(child_page->GetData());
    // 若前次延后的根收缩留下单孩子，删除该叶的最后一项时同时移除两页。
    if (child != nullptr && child->IsLeafPage() && child->GetSize() == 0) {
      transaction->AddIntoDeletedPageSet(child_id);
    } else if (SetParent(child_id, INVALID_PAGE_ID, transaction)) {
      replacement = child_id;
    } else {
      buffer_pool_manager_->UnpinPage(HEADER_PAGE_ID, false);
      return false;
    }
  }

  root_page_id_ = replacement;
  UpdateRootPageId(header_page);
  buffer_pool_manager_->UnpinPage(HEADER_PAGE_ID, true);
  transaction->AddIntoDeletedPageSet(root->GetPageId());
  return true;
}

INDEX_TEMPLATE_ARGUMENTS
void BPLUSTREE_TYPE::UpdateRootPageId(Page *page) {
  auto *header_page = static_cast<HeaderPage *>(page);
  header_page->WLatch();
  if (!header_page->UpdateRecord(index_name_, root_page_id_) && root_page_id_ != INVALID_PAGE_ID) {
    header_page->InsertRecord(index_name_, root_page_id_);
  }
  header_page->WUnlatch();
}

/*
 * This method is used for test only
 * Read data from file and insert one by one
 */
INDEX_TEMPLATE_ARGUMENTS
void BPLUSTREE_TYPE::InsertFromFile(const std::string &file_name, Transaction *transaction) {
  int64_t key;
  std::ifstream input(file_name);
  while (input) {
    input >> key;

    KeyType index_key;
    index_key.SetFromInteger(key);
    RID rid(key);
    Insert(index_key, rid, transaction);
  }
}
/*
 * This method is used for test only
 * Read data from file and remove one by one
 */
INDEX_TEMPLATE_ARGUMENTS
void BPLUSTREE_TYPE::RemoveFromFile(const std::string &file_name, Transaction *transaction) {
  int64_t key;
  std::ifstream input(file_name);
  while (input) {
    input >> key;
    KeyType index_key;
    index_key.SetFromInteger(key);
    Remove(index_key, transaction);
  }
}

/**
 * This method is used for debug only, You don't need to modify
 */
INDEX_TEMPLATE_ARGUMENTS
void BPLUSTREE_TYPE::Draw(BufferPoolManager *bpm, const std::string &outf) {
  const auto root_id = GetRootPageId();
  if (root_id == INVALID_PAGE_ID) {
    LOG_WARN("Draw an empty tree");
    return;
  }
  std::ofstream out(outf);
  out << "digraph G {" << std::endl;
  ToGraph(reinterpret_cast<BPlusTreePage *>(bpm->FetchPage(root_id)->GetData()), bpm, out);
  out << "}" << std::endl;
  out.flush();
  out.close();
}

/**
 * This method is used for debug only, You don't need to modify
 */
INDEX_TEMPLATE_ARGUMENTS
void BPLUSTREE_TYPE::Print(BufferPoolManager *bpm) {
  const auto root_id = GetRootPageId();
  if (root_id == INVALID_PAGE_ID) {
    LOG_WARN("Print an empty tree");
    return;
  }
  ToString(reinterpret_cast<BPlusTreePage *>(bpm->FetchPage(root_id)->GetData()), bpm);
}

/**
 * This method is used for debug only, You don't need to modify
 * @tparam KeyType
 * @tparam ValueType
 * @tparam KeyComparator
 * @param page
 * @param bpm
 * @param out
 */
INDEX_TEMPLATE_ARGUMENTS
void BPLUSTREE_TYPE::ToGraph(BPlusTreePage *page, BufferPoolManager *bpm, std::ofstream &out) const {
  std::string leaf_prefix("LEAF_");
  std::string internal_prefix("INT_");
  if (page->IsLeafPage()) {
    auto *leaf = reinterpret_cast<LeafPage *>(page);
    // Print node name
    out << leaf_prefix << leaf->GetPageId();
    // Print node properties
    out << "[shape=plain color=green ";
    // Print data of the node
    out << "label=<<TABLE BORDER=\"0\" CELLBORDER=\"1\" CELLSPACING=\"0\" CELLPADDING=\"4\">\n";
    // Print data
    out << "<TR><TD COLSPAN=\"" << leaf->GetSize() << "\">P=" << leaf->GetPageId() << "</TD></TR>\n";
    out << "<TR><TD COLSPAN=\"" << leaf->GetSize() << "\">"
        << "max_size=" << leaf->GetMaxSize() << ",min_size=" << leaf->GetMinSize() << ",size=" << leaf->GetSize()
        << "</TD></TR>\n";
    out << "<TR>";
    for (int i = 0; i < leaf->GetSize(); i++) {
      out << "<TD>" << leaf->KeyAt(i) << "</TD>\n";
    }
    out << "</TR>";
    // Print table end
    out << "</TABLE>>];\n";
    // Print Leaf node link if there is a next page
    if (leaf->GetNextPageId() != INVALID_PAGE_ID) {
      out << leaf_prefix << leaf->GetPageId() << " -> " << leaf_prefix << leaf->GetNextPageId() << ";\n";
      out << "{rank=same " << leaf_prefix << leaf->GetPageId() << " " << leaf_prefix << leaf->GetNextPageId() << "};\n";
    }

    // Print parent links if there is a parent
    if (leaf->GetParentPageId() != INVALID_PAGE_ID) {
      out << internal_prefix << leaf->GetParentPageId() << ":p" << leaf->GetPageId() << " -> " << leaf_prefix
          << leaf->GetPageId() << ";\n";
    }
  } else {
    auto *inner = reinterpret_cast<InternalPage *>(page);
    // Print node name
    out << internal_prefix << inner->GetPageId();
    // Print node properties
    out << "[shape=plain color=pink ";  // why not?
    // Print data of the node
    out << "label=<<TABLE BORDER=\"0\" CELLBORDER=\"1\" CELLSPACING=\"0\" CELLPADDING=\"4\">\n";
    // Print data
    out << "<TR><TD COLSPAN=\"" << inner->GetSize() << "\">P=" << inner->GetPageId() << "</TD></TR>\n";
    out << "<TR><TD COLSPAN=\"" << inner->GetSize() << "\">"
        << "max_size=" << inner->GetMaxSize() << ",min_size=" << inner->GetMinSize() << ",size=" << inner->GetSize()
        << "</TD></TR>\n";
    out << "<TR>";
    for (int i = 0; i < inner->GetSize(); i++) {
      out << "<TD PORT=\"p" << inner->ValueAt(i) << "\">";
      if (i > 0) {
        out << inner->KeyAt(i);
      } else {
        out << " ";
      }
      out << "</TD>\n";
    }
    out << "</TR>";
    // Print table end
    out << "</TABLE>>];\n";
    // Print Parent link
    if (inner->GetParentPageId() != INVALID_PAGE_ID) {
      out << internal_prefix << inner->GetParentPageId() << ":p" << inner->GetPageId() << " -> " << internal_prefix
          << inner->GetPageId() << ";\n";
    }
    // Print leaves
    for (int i = 0; i < inner->GetSize(); i++) {
      auto child_page = reinterpret_cast<BPlusTreePage *>(bpm->FetchPage(inner->ValueAt(i))->GetData());
      ToGraph(child_page, bpm, out);
      if (i > 0) {
        auto sibling_page = reinterpret_cast<BPlusTreePage *>(bpm->FetchPage(inner->ValueAt(i - 1))->GetData());
        if (!sibling_page->IsLeafPage() && !child_page->IsLeafPage()) {
          out << "{rank=same " << internal_prefix << sibling_page->GetPageId() << " " << internal_prefix
              << child_page->GetPageId() << "};\n";
        }
        bpm->UnpinPage(sibling_page->GetPageId(), false);
      }
    }
  }
  bpm->UnpinPage(page->GetPageId(), false);
}

/**
 * This function is for debug only, you don't need to modify
 * @tparam KeyType
 * @tparam ValueType
 * @tparam KeyComparator
 * @param page
 * @param bpm
 */
INDEX_TEMPLATE_ARGUMENTS
void BPLUSTREE_TYPE::ToString(BPlusTreePage *page, BufferPoolManager *bpm) const {
  if (page->IsLeafPage()) {
    auto *leaf = reinterpret_cast<LeafPage *>(page);
    std::cout << "Leaf Page: " << leaf->GetPageId() << " parent: " << leaf->GetParentPageId()
              << " next: " << leaf->GetNextPageId() << std::endl;
    for (int i = 0; i < leaf->GetSize(); i++) {
      std::cout << leaf->KeyAt(i) << ",";
    }
    std::cout << std::endl;
    std::cout << std::endl;
  } else {
    auto *internal = reinterpret_cast<InternalPage *>(page);
    std::cout << "Internal Page: " << internal->GetPageId() << " parent: " << internal->GetParentPageId() << std::endl;
    for (int i = 0; i < internal->GetSize(); i++) {
      std::cout << internal->KeyAt(i) << ": " << internal->ValueAt(i) << ",";
    }
    std::cout << std::endl;
    std::cout << std::endl;
    for (int i = 0; i < internal->GetSize(); i++) {
      ToString(reinterpret_cast<BPlusTreePage *>(bpm->FetchPage(internal->ValueAt(i))->GetData()), bpm);
    }
  }
  bpm->UnpinPage(page->GetPageId(), false);
}

template class BPlusTree<GenericKey<4>, RID, GenericComparator<4>>;
template class BPlusTree<GenericKey<8>, RID, GenericComparator<8>>;
template class BPlusTree<GenericKey<16>, RID, GenericComparator<16>>;
template class BPlusTree<GenericKey<32>, RID, GenericComparator<32>>;
template class BPlusTree<GenericKey<64>, RID, GenericComparator<64>>;

}  // namespace bustub
