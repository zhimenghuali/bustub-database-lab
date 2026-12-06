#include <algorithm>
#include <iostream>
#include <memory>
#include <string>

#include "common/exception.h"
#include "common/logger.h"
#include "common/macros.h"
#include "common/rid.h"
#include "storage/index/b_plus_tree.h"
#include "storage/page/header_page.h"

namespace bustub {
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
auto BPLUSTREE_TYPE::IsEmpty() const -> bool { return root_page_id_ == INVALID_PAGE_ID; }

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
  if (IsEmpty()) {
    return false;
  }

  std::unique_ptr<Transaction> local_txn;
  Transaction *txn = transaction;
  if (txn == nullptr) {
    local_txn = std::make_unique<Transaction>(0);
    txn = local_txn.get();
  }

  Page *leaf_page = FindLeafPage(key, Operation::READ, txn);
  if (leaf_page == nullptr) {
    UnlockAndUnpinAll(txn, Operation::READ);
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
/*
 * Insert constant key & value pair into b+ tree
 * if current tree is empty, start new tree, update root page id and insert
 * entry, otherwise insert into leaf page.
 * @return: since we only support unique key, if user try to insert duplicate
 * keys return false, otherwise return true.
 */
INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::Insert(const KeyType &key, const ValueType &value, Transaction *transaction) -> bool {
  std::unique_ptr<Transaction> local_txn;
  Transaction *txn = transaction;
  if (txn == nullptr) {
    local_txn = std::make_unique<Transaction>(0);
    txn = local_txn.get();
  }

  // Empty tree: create the root leaf.
  {
    std::scoped_lock<std::mutex> lock(root_latch_);
    if (root_page_id_ == INVALID_PAGE_ID) {
      page_id_t root_id;
      Page *root_page = buffer_pool_manager_->NewPage(&root_id);
      if (root_page == nullptr) {
        return false;
      }
      auto *leaf = reinterpret_cast<LeafPage *>(root_page->GetData());
      leaf->Init(root_id, INVALID_PAGE_ID, leaf_max_size_);
      leaf->Insert(key, value, comparator_);
      root_page_id_ = root_id;
      UpdateRootPageId(1);
      buffer_pool_manager_->UnpinPage(root_id, true);
      return true;
    }
  }

  Page *leaf_page = FindLeafPage(key, Operation::INSERT, txn);
  if (leaf_page == nullptr) {
    UnlockAndUnpinAll(txn, Operation::INSERT);
    return false;
  }

  auto *leaf = reinterpret_cast<LeafPage *>(leaf_page->GetData());
  if (leaf->Lookup(key, comparator_) >= 0) {
    UnlockAndUnpinAll(txn, Operation::INSERT);
    return false;
  }

  // Fast path: there is room in the leaf. If this insertion fills the leaf, it
  // must be split right away (a page splits as soon as size reaches max_size).
  if (leaf->GetSize() < leaf->GetMaxSize()) {
    bool ok = leaf->Insert(key, value, comparator_);
    if (ok && leaf->GetSize() == leaf->GetMaxSize()) {
      page_id_t filled_leaf_id;
      Page *filled_page = buffer_pool_manager_->NewPage(&filled_leaf_id);
      if (filled_page == nullptr) {
        UnlockAndUnpinAll(txn, Operation::INSERT);
        return ok;
      }
      auto *filled_leaf = reinterpret_cast<LeafPage *>(filled_page->GetData());
      filled_leaf->Init(filled_leaf_id, leaf->GetParentPageId(), leaf_max_size_);

      leaf->MoveHalfTo(filled_leaf);
      filled_leaf->SetNextPageId(leaf->GetNextPageId());
      leaf->SetNextPageId(filled_leaf_id);

      KeyType up_key = filled_leaf->KeyAt(0);
      InsertIntoParent(leaf, up_key, filled_leaf, txn);
      buffer_pool_manager_->UnpinPage(filled_leaf_id, true);
    }
    UnlockAndUnpinAll(txn, Operation::INSERT);
    return ok;
  }

  // The leaf is already full (only reachable through a concurrent split): split
  // it first, then insert into whichever half owns the key.
  page_id_t new_leaf_id;
  Page *new_leaf_page = buffer_pool_manager_->NewPage(&new_leaf_id);
  if (new_leaf_page == nullptr) {
    UnlockAndUnpinAll(txn, Operation::INSERT);
    return false;
  }
  auto *new_leaf = reinterpret_cast<LeafPage *>(new_leaf_page->GetData());
  new_leaf->Init(new_leaf_id, leaf->GetParentPageId(), leaf_max_size_);

  leaf->MoveHalfTo(new_leaf);
  new_leaf->SetNextPageId(leaf->GetNextPageId());
  leaf->SetNextPageId(new_leaf_id);

  KeyType up_key = new_leaf->KeyAt(0);

  bool ok;
  if (comparator_(key, up_key) >= 0) {
    ok = new_leaf->Insert(key, value, comparator_);
  } else {
    ok = leaf->Insert(key, value, comparator_);
  }

  InsertIntoParent(leaf, up_key, new_leaf, txn);

  buffer_pool_manager_->UnpinPage(new_leaf_id, true);
  UnlockAndUnpinAll(txn, Operation::INSERT);
  return ok;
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
  if (IsEmpty()) {
    return;
  }

  std::unique_ptr<Transaction> local_txn;
  Transaction *txn = transaction;
  if (txn == nullptr) {
    local_txn = std::make_unique<Transaction>(0);
    txn = local_txn.get();
  }

  Page *leaf_page = FindLeafPage(key, Operation::DELETE, txn);
  if (leaf_page == nullptr) {
    UnlockAndUnpinAll(txn, Operation::DELETE);
    return;
  }

  auto *leaf = reinterpret_cast<LeafPage *>(leaf_page->GetData());
  int index = leaf->Lookup(key, comparator_);
  if (index < 0) {
    UnlockAndUnpinAll(txn, Operation::DELETE);
    return;
  }

  leaf->RemoveAt(index);

  if (leaf->IsRootPage()) {
    AdjustRoot(leaf_page, leaf, txn);
  } else if (leaf->GetSize() < leaf->GetMinSize()) {
    CoalesceOrRedistribute(leaf_page, leaf, txn);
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
  if (IsEmpty()) {
    return INDEXITERATOR_TYPE();
  }

  page_id_t page_id = root_page_id_;
  Page *page = buffer_pool_manager_->FetchPage(page_id);
  auto *node = reinterpret_cast<BPlusTreePage *>(page->GetData());
  while (!node->IsLeafPage()) {
    auto *internal = reinterpret_cast<InternalPage *>(node);
    page_id_t child_id = internal->ValueAt(0);
    buffer_pool_manager_->UnpinPage(page_id, false);
    page_id = child_id;
    page = buffer_pool_manager_->FetchPage(page_id);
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
  if (IsEmpty()) {
    return INDEXITERATOR_TYPE();
  }

  page_id_t page_id = root_page_id_;
  Page *page = buffer_pool_manager_->FetchPage(page_id);
  auto *node = reinterpret_cast<BPlusTreePage *>(page->GetData());
  while (!node->IsLeafPage()) {
    auto *internal = reinterpret_cast<InternalPage *>(node);
    page_id_t child_id = internal->Lookup(key, comparator_);
    buffer_pool_manager_->UnpinPage(page_id, false);
    page_id = child_id;
    page = buffer_pool_manager_->FetchPage(page_id);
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
    return INDEXITERATOR_TYPE(buffer_pool_manager_, buffer_pool_manager_->FetchPage(next_id), 0);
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
auto BPLUSTREE_TYPE::GetRootPageId() -> page_id_t { return root_page_id_; }

/*****************************************************************************
 * UTILITIES AND DEBUG
 *****************************************************************************/

/**
 * Walk down from the root, latching pages with the crab protocol. Returns the
 * leaf page with its latch held (and every still-held ancestor latched too).
 * The caller is responsible for releasing them through UnlockAndUnpinAll().
 */
INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::FindLeafPage(const KeyType &key, Operation op, Transaction *transaction, bool left_most)
    -> Page * {
  int retries = 0;
  while (true) {
    page_id_t root_id;
    {
      std::scoped_lock<std::mutex> lock(root_latch_);
      root_id = root_page_id_;
    }
    if (root_id == INVALID_PAGE_ID) {
      return nullptr;
    }

    Page *page = buffer_pool_manager_->FetchPage(root_id);
    if (op == Operation::READ) {
      page->RLatch();
    } else {
      page->WLatch();
    }
    transaction->AddIntoPageSet(page);

    auto *node = reinterpret_cast<BPlusTreePage *>(page->GetData());
    while (!node->IsLeafPage()) {
      auto *internal = reinterpret_cast<InternalPage *>(node);
      page_id_t child_id = left_most ? internal->ValueAt(0) : internal->Lookup(key, comparator_);

      Page *child_page = buffer_pool_manager_->FetchPage(child_id);
      if (op == Operation::READ) {
        child_page->RLatch();
      } else {
        child_page->WLatch();
      }

      auto *child = reinterpret_cast<BPlusTreePage *>(child_page->GetData());

      bool safe = false;
      if (op == Operation::READ) {
        safe = true;
      } else if (op == Operation::INSERT) {
        // A page splits as soon as its size reaches max_size, so an insert is
        // only guaranteed not to split it when size + 1 < max_size.
        safe = child->GetSize() + 1 < child->GetMaxSize();
      } else {
        safe = child->GetSize() > child->GetMinSize();
      }

      if (safe) {
        // The child will not split/merge, so every ancestor latch can be dropped.
        for (Page *held : *transaction->GetPageSet()) {
          if (op == Operation::READ) {
            held->RUnlatch();
          } else {
            held->WUnlatch();
          }
          buffer_pool_manager_->UnpinPage(held->GetPageId(), false);
        }
        transaction->GetPageSet()->clear();
      }

      transaction->AddIntoPageSet(child_page);
      page = child_page;
      node = child;
    }

    // While we were waiting for this leaf's latch, another thread may have split
    // it, in which case `key` now belongs to a leaf further to the right. The
    // leaf is latched here, so its contents and next pointer are stable.
    //
    // A leaf covers the half-open range [its first key, right sibling's first
    // key). A key larger than this leaf's current maximum can therefore still
    // belong here (it would simply be appended), so the boundary must come from
    // the right sibling, not from KeyAt(size - 1).
    auto *leaf = reinterpret_cast<LeafPage *>(page->GetData());
    bool belongs_here = true;
    if (!left_most) {
      page_id_t next_id = leaf->GetNextPageId();
      if (next_id != INVALID_PAGE_ID) {
        Page *next_page = buffer_pool_manager_->FetchPage(next_id);
        if (next_page != nullptr) {
          auto *next_leaf = reinterpret_cast<LeafPage *>(next_page->GetData());
          if (next_leaf->GetSize() > 0) {
            belongs_here = comparator_(key, next_leaf->KeyAt(0)) < 0;
          }
          buffer_pool_manager_->UnpinPage(next_id, false);
        }
      }
    }

    if (belongs_here) {
      return page;
    }
    // The key does not belong to this leaf. Do NOT walk the leaf chain while
    // holding latches: moving right would drop the ancestor latches and turn the
    // later parent lookup into a child->parent (reverse order) acquisition,
    // which can deadlock against a concurrent top-down traversal. Release
    // everything and retry from the root instead, keeping a single lock order.
    UnlockAndUnpinAll(transaction, op);
    retries++;
    BUSTUB_ASSERT(retries <= 100000, "FindLeafPage gave up after too many retries");
  }
}

INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::GetMinKeyOfSubtree(page_id_t page_id) -> KeyType {
  Page *page = buffer_pool_manager_->FetchPage(page_id);
  auto *node = reinterpret_cast<BPlusTreePage *>(page->GetData());
  while (!node->IsLeafPage()) {
    auto *internal = reinterpret_cast<InternalPage *>(node);
    page_id_t child_id = internal->ValueAt(0);
    buffer_pool_manager_->UnpinPage(page->GetPageId(), false);
    page = buffer_pool_manager_->FetchPage(child_id);
    node = reinterpret_cast<BPlusTreePage *>(page->GetData());
  }
  auto *leaf = reinterpret_cast<LeafPage *>(node);
  KeyType key = leaf->KeyAt(0);
  buffer_pool_manager_->UnpinPage(page->GetPageId(), false);
  return key;
}

INDEX_TEMPLATE_ARGUMENTS
void BPLUSTREE_TYPE::UnlockAndUnpinAll(Transaction *transaction, Operation op) {
  for (Page *page : *transaction->GetPageSet()) {
    if (op == Operation::READ) {
      page->RUnlatch();
    } else {
      page->WUnlatch();
    }
    buffer_pool_manager_->UnpinPage(page->GetPageId(), op != Operation::READ);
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
void BPLUSTREE_TYPE::InsertIntoParent(BPlusTreePage *old_node, const KeyType &key, BPlusTreePage *new_node,
                                      Transaction *transaction) {
  // Locate old_node's parent through the latch chain we are already holding.
  // Relying on old_node->GetParentPageId() here would race with a concurrent
  // split of that parent, which rewrites the parent pointers of its children
  // while they are not latched.
  Page *parent_page = nullptr;
  Page *previous = nullptr;
  for (Page *held : *transaction->GetPageSet()) {
    if (held->GetPageId() == old_node->GetPageId()) {
      parent_page = previous;
      break;
    }
    previous = held;
  }

  if (parent_page == nullptr) {
    BUSTUB_ASSERT(old_node->IsRootPage(), "the top of the latch chain must be the root");

    // The tree grew by one level: build a new root with two children.
    page_id_t root_id;
    Page *root_page = buffer_pool_manager_->NewPage(&root_id);
    auto *root = reinterpret_cast<InternalPage *>(root_page->GetData());
    root->Init(root_id, INVALID_PAGE_ID, internal_max_size_);
    root->SetValueAt(0, old_node->GetPageId());
    root->SetKeyAt(1, key);
    root->SetValueAt(1, new_node->GetPageId());
    root->SetSize(2);

    old_node->SetParentPageId(root_id);
    new_node->SetParentPageId(root_id);

    {
      std::scoped_lock<std::mutex> lock(root_latch_);
      root_page_id_ = root_id;
      UpdateRootPageId(0);
    }
    buffer_pool_manager_->UnpinPage(root_id, true);
    return;
  }

  page_id_t parent_id = parent_page->GetPageId();
  auto *parent = reinterpret_cast<InternalPage *>(parent_page->GetData());

  parent->InsertNodeAfter(old_node->GetPageId(), key, new_node->GetPageId());
  new_node->SetParentPageId(parent_id);

  if (parent->GetSize() < parent->GetMaxSize()) {
    return;
  }

  // The parent overflowed: split it as well and recurse upwards.
  page_id_t new_parent_id;
  Page *new_parent_page = buffer_pool_manager_->NewPage(&new_parent_id);
  auto *new_parent = reinterpret_cast<InternalPage *>(new_parent_page->GetData());
  new_parent->Init(new_parent_id, parent->GetParentPageId(), internal_max_size_);

  parent->MoveHalfTo(new_parent);
  KeyType up_key = new_parent->KeyAt(0);

  for (int i = 0; i < new_parent->GetSize(); i++) {
    page_id_t child_id = new_parent->ValueAt(i);
    Page *child_page = buffer_pool_manager_->FetchPage(child_id);
    reinterpret_cast<BPlusTreePage *>(child_page->GetData())->SetParentPageId(new_parent_id);
    buffer_pool_manager_->UnpinPage(child_id, true);
  }

  InsertIntoParent(parent, up_key, new_parent, transaction);
  buffer_pool_manager_->UnpinPage(new_parent_id, true);
}

INDEX_TEMPLATE_ARGUMENTS
void BPLUSTREE_TYPE::CoalesceOrRedistribute(Page *node_page, BPlusTreePage *node, Transaction *transaction) {
  if (node->IsRootPage()) {
    AdjustRoot(node_page, node, transaction);
    return;
  }

  page_id_t parent_id = node->GetParentPageId();
  Page *parent_page = FindLatchedPage(transaction, parent_id);
  if (parent_page == nullptr) {
    parent_page = buffer_pool_manager_->FetchPage(parent_id);
    parent_page->WLatch();
    transaction->AddIntoPageSet(parent_page);
  }
  auto *parent = reinterpret_cast<InternalPage *>(parent_page->GetData());

  int index = parent->ValueIndex(node->GetPageId());
  BUSTUB_ASSERT(index >= 0, "the underflowed node is not a child of its recorded parent");

  int neighbor_index = (index == 0) ? 1 : index - 1;
  if (neighbor_index >= parent->GetSize() || neighbor_index < 0) {
    return;
  }

  page_id_t neighbor_id = parent->ValueAt(neighbor_index);
  Page *neighbor_page = buffer_pool_manager_->FetchPage(neighbor_id);
  neighbor_page->WLatch();
  auto *neighbor = reinterpret_cast<BPlusTreePage *>(neighbor_page->GetData());

  int left_index = std::min(index, neighbor_index);
  int right_index = std::max(index, neighbor_index);
  Page *left_page = (left_index == index) ? node_page : neighbor_page;
  Page *right_page = (left_index == index) ? neighbor_page : node_page;
  auto *left = reinterpret_cast<BPlusTreePage *>(left_page->GetData());
  auto *right = reinterpret_cast<BPlusTreePage *>(right_page->GetData());

  if (neighbor->GetSize() > neighbor->GetMinSize()) {
    Redistribute(left_page, left, right_page, right, parent, right_index);
  } else {
    Coalesce(left_page, left, right_page, right, parent, right_index, transaction);
  }

  neighbor_page->WUnlatch();
  buffer_pool_manager_->UnpinPage(neighbor_id, true);
}

INDEX_TEMPLATE_ARGUMENTS
void BPLUSTREE_TYPE::Redistribute(Page *left_page, BPlusTreePage *left, Page *right_page, BPlusTreePage *right,
                                  InternalPage *parent, int right_index) {
  KeyType middle_key = parent->KeyAt(right_index);

  if (left->IsLeafPage()) {
    auto *left_leaf = reinterpret_cast<LeafPage *>(left);
    auto *right_leaf = reinterpret_cast<LeafPage *>(right);
    right_leaf->MoveFirstToEndOf(left_leaf);
  } else {
    auto *left_internal = reinterpret_cast<InternalPage *>(left);
    auto *right_internal = reinterpret_cast<InternalPage *>(right);
    right_internal->MoveFirstToEndOf(left_internal, middle_key);
  }

  FixParentKey(parent, right_index);
}

INDEX_TEMPLATE_ARGUMENTS
void BPLUSTREE_TYPE::Coalesce(Page *left_page, BPlusTreePage *left, Page *right_page, BPlusTreePage *right,
                              InternalPage *parent, int right_index, Transaction *transaction) {
  KeyType middle_key = parent->KeyAt(right_index);

  if (left->IsLeafPage()) {
    auto *left_leaf = reinterpret_cast<LeafPage *>(left);
    auto *right_leaf = reinterpret_cast<LeafPage *>(right);
    right_leaf->MoveAllTo(left_leaf);
    left_leaf->SetNextPageId(right_leaf->GetNextPageId());
  } else {
    auto *left_internal = reinterpret_cast<InternalPage *>(left);
    auto *right_internal = reinterpret_cast<InternalPage *>(right);
    right_internal->MoveAllTo(left_internal, middle_key);
  }

  parent->RemoveAt(right_index);
  transaction->AddIntoDeletedPageSet(right->GetPageId());

  if (parent->GetSize() < parent->GetMinSize()) {
    CoalesceOrRedistribute(nullptr, parent, transaction);
  } else if (parent->IsRootPage() && parent->GetSize() == 1) {
    AdjustRoot(nullptr, parent, transaction);
  }
}

INDEX_TEMPLATE_ARGUMENTS
void BPLUSTREE_TYPE::AdjustRoot(Page *root_page, BPlusTreePage *root, Transaction *transaction) {
  if (root->IsLeafPage()) {
    if (root->GetSize() == 0) {
      page_id_t root_id = root->GetPageId();
      {
        std::scoped_lock<std::mutex> lock(root_latch_);
        root_page_id_ = INVALID_PAGE_ID;
        UpdateRootPageId(0);
      }
      transaction->AddIntoDeletedPageSet(root_id);
    }
    return;
  }

  if (root->GetSize() == 1) {
    // The root lost its separator: its only child becomes the new root.
    auto *internal = reinterpret_cast<InternalPage *>(root);
    page_id_t child_id = internal->ValueAt(0);
    Page *child_page = buffer_pool_manager_->FetchPage(child_id);
    reinterpret_cast<BPlusTreePage *>(child_page->GetData())->SetParentPageId(INVALID_PAGE_ID);
    buffer_pool_manager_->UnpinPage(child_id, true);

    page_id_t root_id = root->GetPageId();
    {
      std::scoped_lock<std::mutex> lock(root_latch_);
      root_page_id_ = child_id;
      UpdateRootPageId(0);
    }
    transaction->AddIntoDeletedPageSet(root_id);
  }
}

INDEX_TEMPLATE_ARGUMENTS
void BPLUSTREE_TYPE::FixParentKey(InternalPage *parent, int index) {
  if (index <= 0 || index >= parent->GetSize()) {
    return;
  }
  KeyType min_key = GetMinKeyOfSubtree(parent->ValueAt(index));
  parent->SetKeyAt(index, min_key);
}

/*
 * Update/Insert root page id in header page(where page_id = 0, header_page is
 * defined under include/page/header_page.h)
 * Call this method everytime root page id is changed.
 * @parameter: insert_record      default value is false. When set to true,
 * insert a record <index_name, root_page_id> into header page instead of
 * updating it.
 */
INDEX_TEMPLATE_ARGUMENTS
void BPLUSTREE_TYPE::UpdateRootPageId(int insert_record) {
  auto *header_page = static_cast<HeaderPage *>(buffer_pool_manager_->FetchPage(HEADER_PAGE_ID));
  if (insert_record != 0) {
    // create a new record<index_name + root_page_id> in header_page
    header_page->InsertRecord(index_name_, root_page_id_);
  } else {
    // update root_page_id in header_page
    header_page->UpdateRecord(index_name_, root_page_id_);
  }
  buffer_pool_manager_->UnpinPage(HEADER_PAGE_ID, true);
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
  if (IsEmpty()) {
    LOG_WARN("Draw an empty tree");
    return;
  }
  std::ofstream out(outf);
  out << "digraph G {" << std::endl;
  ToGraph(reinterpret_cast<BPlusTreePage *>(bpm->FetchPage(root_page_id_)->GetData()), bpm, out);
  out << "}" << std::endl;
  out.flush();
  out.close();
}

/**
 * This method is used for debug only, You don't need to modify
 */
INDEX_TEMPLATE_ARGUMENTS
void BPLUSTREE_TYPE::Print(BufferPoolManager *bpm) {
  if (IsEmpty()) {
    LOG_WARN("Print an empty tree");
    return;
  }
  ToString(reinterpret_cast<BPlusTreePage *>(bpm->FetchPage(root_page_id_)->GetData()), bpm);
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
