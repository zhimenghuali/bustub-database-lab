//===----------------------------------------------------------------------===//
//
//                         BusTub
//
// b_plus_tree_delete_test.cpp
//
// Identification: test/storage/b_plus_tree_delete_test.cpp
//
// Copyright (c) 2015-2021, Carnegie Mellon University Database Group
//
//===----------------------------------------------------------------------===//

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <map>
#include <numeric>

#include "buffer/buffer_pool_manager_instance.h"
#include "common/exception.h"
#include "gtest/gtest.h"
#include "storage/disk/disk_manager_memory.h"
#include "storage/index/b_plus_tree.h"
#include "test_util.h"  // NOLINT

namespace bustub {

TEST(BPlusTreeTests, DeleteTest1) {
  // create KeyComparator and index schema
  auto key_schema = ParseCreateStatement("a bigint");
  GenericComparator<8> comparator(key_schema.get());

  auto *disk_manager = new DiskManager("test.db");
  BufferPoolManager *bpm = new BufferPoolManagerInstance(50, disk_manager);
  // create b+ tree
  BPlusTree<GenericKey<8>, RID, GenericComparator<8>> tree("foo_pk", bpm, comparator);
  GenericKey<8> index_key;
  RID rid;
  // create transaction
  auto *transaction = new Transaction(0);

  // create and fetch header_page
  page_id_t page_id;
  auto header_page = bpm->NewPage(&page_id);
  (void)header_page;

  std::vector<int64_t> keys = {1, 2, 3, 4, 5};
  for (auto key : keys) {
    int64_t value = key & 0xFFFFFFFF;
    rid.Set(static_cast<int32_t>(key >> 32), value);
    index_key.SetFromInteger(key);
    tree.Insert(index_key, rid, transaction);
  }

  std::vector<RID> rids;
  for (auto key : keys) {
    rids.clear();
    index_key.SetFromInteger(key);
    tree.GetValue(index_key, &rids);
    EXPECT_EQ(rids.size(), 1);

    int64_t value = key & 0xFFFFFFFF;
    EXPECT_EQ(rids[0].GetSlotNum(), value);
  }

  std::vector<int64_t> remove_keys = {1, 5};
  for (auto key : remove_keys) {
    index_key.SetFromInteger(key);
    tree.Remove(index_key, transaction);
  }

  int64_t size = 0;
  bool is_present;

  for (auto key : keys) {
    rids.clear();
    index_key.SetFromInteger(key);
    is_present = tree.GetValue(index_key, &rids);

    if (!is_present) {
      EXPECT_NE(std::find(remove_keys.begin(), remove_keys.end(), key), remove_keys.end());
    } else {
      EXPECT_EQ(rids.size(), 1);
      EXPECT_EQ(rids[0].GetPageId(), 0);
      EXPECT_EQ(rids[0].GetSlotNum(), key);
      size = size + 1;
    }
  }

  EXPECT_EQ(size, 3);

  bpm->UnpinPage(HEADER_PAGE_ID, true);
  delete transaction;
  delete disk_manager;
  delete bpm;
  remove("test.db");
  remove("test.log");
}

TEST(BPlusTreeTests, DeleteTest2) {
  // create KeyComparator and index schema
  auto key_schema = ParseCreateStatement("a bigint");
  GenericComparator<8> comparator(key_schema.get());

  auto *disk_manager = new DiskManager("test.db");
  BufferPoolManager *bpm = new BufferPoolManagerInstance(50, disk_manager);
  // create b+ tree
  BPlusTree<GenericKey<8>, RID, GenericComparator<8>> tree("foo_pk", bpm, comparator);
  GenericKey<8> index_key;
  RID rid;
  // create transaction
  auto *transaction = new Transaction(0);

  // create and fetch header_page
  page_id_t page_id;
  auto header_page = bpm->NewPage(&page_id);
  (void)header_page;

  std::vector<int64_t> keys = {1, 2, 3, 4, 5};
  for (auto key : keys) {
    int64_t value = key & 0xFFFFFFFF;
    rid.Set(static_cast<int32_t>(key >> 32), value);
    index_key.SetFromInteger(key);
    tree.Insert(index_key, rid, transaction);
  }

  std::vector<RID> rids;
  for (auto key : keys) {
    rids.clear();
    index_key.SetFromInteger(key);
    tree.GetValue(index_key, &rids);
    EXPECT_EQ(rids.size(), 1);

    int64_t value = key & 0xFFFFFFFF;
    EXPECT_EQ(rids[0].GetSlotNum(), value);
  }

  std::vector<int64_t> remove_keys = {1, 5, 3, 4};
  for (auto key : remove_keys) {
    index_key.SetFromInteger(key);
    tree.Remove(index_key, transaction);
  }

  int64_t size = 0;
  bool is_present;

  for (auto key : keys) {
    rids.clear();
    index_key.SetFromInteger(key);
    is_present = tree.GetValue(index_key, &rids);

    if (!is_present) {
      EXPECT_NE(std::find(remove_keys.begin(), remove_keys.end(), key), remove_keys.end());
    } else {
      EXPECT_EQ(rids.size(), 1);
      EXPECT_EQ(rids[0].GetPageId(), 0);
      EXPECT_EQ(rids[0].GetSlotNum(), key);
      size = size + 1;
    }
  }

  EXPECT_EQ(size, 1);

  bpm->UnpinPage(HEADER_PAGE_ID, true);
  delete transaction;
  delete disk_manager;
  delete bpm;
  remove("test.db");
  remove("test.log");
}

TEST(BPlusTreeTests, RedistributesIntoUnderfilledRightLeaf) {
  auto key_schema = ParseCreateStatement("a bigint");
  GenericComparator<8> comparator(key_schema.get());
  DiskManagerUnlimitedMemory disk;
  BufferPoolManagerInstance bpm(16, &disk);
  BPlusTree<GenericKey<8>, RID, GenericComparator<8>> tree("leaf_pk", &bpm, comparator, 3, 4);
  page_id_t header_id;
  ASSERT_NE(bpm.NewPage(&header_id), nullptr);

  GenericKey<8> key;
  for (auto slot : {2, 4, 6, 1}) {
    key.SetFromInteger(slot);
    ASSERT_TRUE(tree.Insert(key, RID(0, slot)));
  }
  // 删除后左叶有 [1, 2]，右叶为空，必须从左叶借一项。
  for (auto slot : {6, 4}) {
    key.SetFromInteger(slot);
    tree.Remove(key);
  }
  auto iterator = tree.Begin();
  for (auto slot : {1, 2}) {
    ASSERT_FALSE(iterator.IsEnd());
    EXPECT_EQ((*iterator).second, RID(0, slot));
    ++iterator;
  }
  EXPECT_TRUE(iterator.IsEnd());
  EXPECT_TRUE(bpm.UnpinPage(header_id, true));
}

namespace {
void CheckParentLinks(BufferPoolManager &bpm, page_id_t page_id, page_id_t parent_id, int min_leaf_depth = 0) {
  using InternalPage = BPlusTreeInternalPage<GenericKey<8>, page_id_t, GenericComparator<8>>;
  Page *page = bpm.FetchPage(page_id);
  ASSERT_NE(page, nullptr);
  auto *node = reinterpret_cast<BPlusTreePage *>(page->GetData());
  EXPECT_EQ(node->GetParentPageId(), parent_id) << "page " << page_id;
  EXPECT_GE(node->GetSize(), node->GetMinSize()) << "page " << page_id;
  EXPECT_LE(node->GetSize(), node->GetMaxSize()) << "page " << page_id;
  std::vector<page_id_t> children;
  if (node->IsLeafPage()) {
    EXPECT_LE(min_leaf_depth, 0);
  } else {
    auto *internal = reinterpret_cast<InternalPage *>(node);
    for (int i = 0; i < internal->GetSize(); i++) {
      children.push_back(internal->ValueAt(i));
    }
  }
  EXPECT_TRUE(bpm.UnpinPage(page_id, false));
  for (auto child_id : children) {
    CheckParentLinks(bpm, child_id, page_id, min_leaf_depth - 1);
  }
}

using TestTree = BPlusTree<GenericKey<8>, RID, GenericComparator<8>>;
using TestInternalPage = BPlusTreeInternalPage<GenericKey<8>, page_id_t, GenericComparator<8>>;

class PressureBufferPool : public BufferPoolManagerInstance {
 public:
  explicit PressureBufferPool(DiskManager *disk) : BufferPoolManagerInstance(6, disk) { pins_.reserve(GetPoolSize()); }

  void ExhaustOnFetch(page_id_t target, page_id_t preceding = INVALID_PAGE_ID) {
    target_ = target;
    preceding_ = preceding;
    fetched_preceding_ = false;
  }

  auto Failed() const -> bool { return failed_; }
  auto FetchedPreceding() const -> bool { return fetched_preceding_; }
  auto PressurePins() const -> size_t { return pins_.size(); }

  void ReleasePressure() {
    for (const auto id : pins_) {
      EXPECT_TRUE(UnpinPage(id, false));
    }
    pins_.clear();
  }

 protected:
  auto FetchPgImp(page_id_t id) -> Page * override {
    if (id == target_) {
      target_ = INVALID_PAGE_ID;
      page_id_t pinned_id = INVALID_PAGE_ID;
      while (NewPgImp(&pinned_id) != nullptr) {
        pins_.push_back(pinned_id);
      }
      Page *page = BufferPoolManagerInstance::FetchPgImp(id);
      failed_ = page == nullptr;
      return page;
    }
    Page *page = BufferPoolManagerInstance::FetchPgImp(id);
    if (id == preceding_ && page != nullptr && target_ != INVALID_PAGE_ID) {
      fetched_preceding_ = true;
    }
    return page;
  }

 private:
  page_id_t target_{INVALID_PAGE_ID};
  page_id_t preceding_{INVALID_PAGE_ID};
  std::vector<page_id_t> pins_;
  bool failed_{false};
  bool fetched_preceding_{false};
};

template <typename Operation>
void ExpectOutOfMemory(Operation operation) {
  try {
    operation();
    ADD_FAILURE() << "expected OUT_OF_MEMORY";
  } catch (const Exception &error) {
    EXPECT_EQ(error.GetType(), ExceptionType::OUT_OF_MEMORY);
  }
}

void CheckContents(TestTree &tree, const std::vector<int64_t> &keys) {
  GenericKey<8> key;
  for (const auto value : keys) {
    SCOPED_TRACE(value);
    key.SetFromInteger(value);
    const RID rid(0, static_cast<uint32_t>(value));
    std::vector<RID> result;
    EXPECT_TRUE(tree.GetValue(key, &result));
    EXPECT_EQ(result, std::vector<RID>{rid});
  }
  auto iterator = tree.Begin();
  for (const auto value : keys) {
    SCOPED_TRACE(value);
    ASSERT_FALSE(iterator.IsEnd());
    int64_t scanned_key;
    std::memcpy(&scanned_key, (*iterator).first.data_, sizeof(scanned_key));
    EXPECT_EQ(scanned_key, value);
    EXPECT_EQ((*iterator).second, RID(0, static_cast<uint32_t>(value)));
    ++iterator;
  }
  EXPECT_TRUE(iterator.IsEnd());
}
}  // namespace

TEST(BPlusTreeTests, SplitRollsBackWhenMoverLosesBufferFrames) {
  auto schema = ParseCreateStatement("a bigint");
  DiskManagerUnlimitedMemory disk;
  PressureBufferPool bpm(&disk);
  TestTree tree("split_undo", &bpm, GenericComparator<8>(schema.get()), 4, 4);
  page_id_t header_id;
  ASSERT_NE(bpm.NewPage(&header_id), nullptr);
  ASSERT_TRUE(bpm.UnpinPage(header_id, true));

  GenericKey<8> key;
  for (uint32_t slot : {10, 20, 30, 40, 50, 60, 1, 2, 0}) {
    key.SetFromInteger(slot);
    ASSERT_TRUE(tree.Insert(key, RID(0, slot)));
  }
  const auto root_id = tree.GetRootPageId();
  Page *root_page = bpm.FetchPage(root_id);
  ASSERT_NE(root_page, nullptr);
  const auto *root = reinterpret_cast<const TestInternalPage *>(root_page->GetData());
  ASSERT_FALSE(root->IsLeafPage());
  ASSERT_EQ(root->GetSize(), 4);
  bpm.ExhaustOnFetch(root->ValueAt(3), root->ValueAt(2));
  ASSERT_TRUE(bpm.UnpinPage(root_id, false));
  key.SetFromInteger(7);
  ExpectOutOfMemory([&] { tree.Insert(key, RID(0, 7)); });
  ASSERT_TRUE(bpm.Failed());
  EXPECT_TRUE(bpm.FetchedPreceding());
  EXPECT_EQ(bpm.PressurePins(), 2);
  EXPECT_EQ(tree.GetRootPageId(), root_id);
  CheckContents(tree, {0, 1, 2, 10, 20, 30, 40, 50, 60});
  CheckParentLinks(bpm, root_id, INVALID_PAGE_ID);

  bpm.ReleasePressure();
  ASSERT_TRUE(tree.Insert(key, RID(0, 7)));
  CheckContents(tree, {0, 1, 2, 7, 10, 20, 30, 40, 50, 60});
  CheckParentLinks(bpm, tree.GetRootPageId(), INVALID_PAGE_ID, 2);
}

TEST(BPlusTreeTests, DeleteRollsBackWhenInternalRebalanceLosesBufferFrames) {
  enum class Failure { SIBLING, BORROW, MERGE };
  for (auto failure : {Failure::SIBLING, Failure::BORROW, Failure::MERGE}) {
    const bool merge = failure == Failure::MERGE;
    SCOPED_TRACE(static_cast<int>(failure));
    auto schema = ParseCreateStatement("a bigint");
    DiskManagerUnlimitedMemory disk;
    PressureBufferPool bpm(&disk);
    const auto internal_capacity = merge ? 6 : 4;
    const uint32_t key_count = merge ? 14 : 10;
    TestTree tree("delete_undo", &bpm, GenericComparator<8>(schema.get()), 4, internal_capacity);
    page_id_t header_id;
    ASSERT_NE(bpm.NewPage(&header_id), nullptr);
    ASSERT_TRUE(bpm.UnpinPage(header_id, true));

    GenericKey<8> key;
    std::vector<int64_t> keys;
    for (uint32_t slot = 1; slot <= key_count; ++slot) {
      key.SetFromInteger(slot);
      ASSERT_TRUE(tree.Insert(key, RID(0, slot)));
      keys.push_back(slot);
    }
    if (merge) {
      // 让右内部页恰好有三个孩子，合并到第三个孩子时注入故障。
      key.SetFromInteger(key_count - 1);
      tree.Remove(key);
      keys.erase(keys.end() - 2);
    }

    const auto root_id = tree.GetRootPageId();
    Page *root_page = bpm.FetchPage(root_id);
    ASSERT_NE(root_page, nullptr);
    const auto *root = reinterpret_cast<const TestInternalPage *>(root_page->GetData());
    ASSERT_FALSE(root->IsLeafPage());
    ASSERT_EQ(root->GetSize(), 2);
    const auto right_id = root->ValueAt(1);
    ASSERT_TRUE(bpm.UnpinPage(root_id, false));
    if (failure == Failure::SIBLING) {
      bpm.ExhaustOnFetch(right_id);
    } else {
      Page *right_page = bpm.FetchPage(right_id);
      ASSERT_NE(right_page, nullptr);
      const auto *right = reinterpret_cast<const TestInternalPage *>(right_page->GetData());
      ASSERT_FALSE(right->IsLeafPage());
      ASSERT_EQ(right->GetSize(), 3);
      bpm.ExhaustOnFetch(right->ValueAt(merge ? 2 : 0), merge ? right->ValueAt(1) : INVALID_PAGE_ID);
      ASSERT_TRUE(bpm.UnpinPage(right_id, false));
    }

    key.SetFromInteger(1);
    ExpectOutOfMemory([&] { tree.Remove(key); });
    ASSERT_TRUE(bpm.Failed());
    EXPECT_EQ(bpm.FetchedPreceding(), merge);
    EXPECT_EQ(bpm.PressurePins(), failure == Failure::SIBLING ? 4 : 3);
    EXPECT_EQ(tree.GetRootPageId(), root_id);
    CheckContents(tree, keys);
    CheckParentLinks(bpm, root_id, INVALID_PAGE_ID, 2);

    bpm.ReleasePressure();
    tree.Remove(key);
    keys.erase(keys.begin());
    std::vector<RID> result;
    EXPECT_FALSE(tree.GetValue(key, &result));
    CheckContents(tree, keys);
    CheckParentLinks(bpm, tree.GetRootPageId(), INVALID_PAGE_ID);
  }
}

TEST(BPlusTreeTests, ReportsResourceExhaustionWhenRootCannotBeFetched) {
  auto schema = ParseCreateStatement("a bigint");
  DiskManagerUnlimitedMemory disk;
  BufferPoolManagerInstance bpm(2, &disk);
  TestTree tree("read_oom", &bpm, GenericComparator<8>(schema.get()), 4, 4);
  page_id_t header_id;
  ASSERT_NE(bpm.NewPage(&header_id), nullptr);
  ASSERT_TRUE(bpm.UnpinPage(header_id, true));
  GenericKey<8> key;
  key.SetFromInteger(7);
  std::vector<RID> result;
  EXPECT_FALSE(tree.GetValue(key, &result));
  EXPECT_TRUE(tree.Begin().IsEnd());
  EXPECT_TRUE(tree.Begin(key).IsEnd());
  EXPECT_NO_THROW(tree.Remove(key));
  ASSERT_TRUE(tree.Insert(key, RID(0, 7)));
  const auto root_id = tree.GetRootPageId();
  page_id_t extras[2];
  for (auto &id : extras) {
    ASSERT_NE(bpm.NewPage(&id), nullptr);
  }
  ASSERT_EQ(bpm.FetchPage(root_id), nullptr);
  Transaction txn(0);
  ExpectOutOfMemory([&] { tree.GetValue(key, &result, &txn); });
  EXPECT_TRUE(txn.GetPageSet()->empty());
  ExpectOutOfMemory([&] { tree.Remove(key, &txn); });
  EXPECT_TRUE(txn.GetPageSet()->empty());
  ExpectOutOfMemory([&] { tree.Begin(); });
  ExpectOutOfMemory([&] { tree.Begin(key); });
  for (auto id : extras) {
    EXPECT_TRUE(bpm.UnpinPage(id, false));
  }
  ASSERT_TRUE(tree.GetValue(key, &result, &txn));
  EXPECT_EQ(result, std::vector<RID>{RID(0, 7)});
  {
    auto iterator = tree.Begin(key);
    ASSERT_FALSE(iterator.IsEnd());
    EXPECT_EQ((*iterator).second, RID(0, 7));
  }
  Page *root = bpm.FetchPage(root_id);
  ASSERT_NE(root, nullptr);
  EXPECT_EQ(root->GetPinCount(), 1);
  EXPECT_TRUE(bpm.UnpinPage(root_id, false));
  tree.Remove(key, &txn);
  EXPECT_TRUE(tree.IsEmpty());
}

TEST(BPlusTreeTests, ReportsExhaustionWhenFollowingChildOrNextLeaf) {
  auto schema = ParseCreateStatement("a bigint");
  DiskManagerUnlimitedMemory disk;
  PressureBufferPool bpm(&disk);
  TestTree tree("scan_oom", &bpm, GenericComparator<8>(schema.get()), 4, 4);
  page_id_t header_id;
  ASSERT_NE(bpm.NewPage(&header_id), nullptr);
  ASSERT_TRUE(bpm.UnpinPage(header_id, true));
  GenericKey<8> key;
  for (uint32_t slot : {10, 20, 30, 40}) {
    key.SetFromInteger(slot);
    ASSERT_TRUE(tree.Insert(key, RID(0, slot)));
  }
  const auto root_id = tree.GetRootPageId();
  Page *page = bpm.FetchPage(root_id);
  ASSERT_NE(page, nullptr);
  const auto *root = reinterpret_cast<const TestInternalPage *>(page->GetData());
  ASSERT_FALSE(root->IsLeafPage());
  const auto left_id = root->ValueAt(0);
  const auto right_id = root->ValueAt(1);
  ASSERT_TRUE(bpm.UnpinPage(root_id, false));

  const auto fail_fetch = [&bpm](page_id_t target, auto operation, size_t pins) {
    bpm.ExhaustOnFetch(target);
    ExpectOutOfMemory(operation);
    EXPECT_TRUE(bpm.Failed());
    EXPECT_EQ(bpm.PressurePins(), pins);
    bpm.ReleasePressure();
  };
  key.SetFromInteger(10);
  Transaction txn(0);
  std::vector<RID> result;
  fail_fetch(left_id, [&] { tree.GetValue(key, &result, &txn); }, 5);
  EXPECT_TRUE(txn.GetPageSet()->empty());
  fail_fetch(left_id, [&] { tree.Remove(key, &txn); }, 5);
  EXPECT_TRUE(txn.GetPageSet()->empty());
  fail_fetch(left_id, [&] { tree.Begin(); }, 6);
  fail_fetch(left_id, [&] { tree.Begin(key); }, 6);
  key.SetFromInteger(25);
  fail_fetch(right_id, [&] { tree.Begin(key); }, 6);
  CheckContents(tree, {10, 20, 30, 40});

  page_id_t extras[5];
  for (auto &id : extras) {
    ASSERT_NE(bpm.NewPage(&id), nullptr);
  }
  auto iterator = tree.Begin(key);
  for (uint32_t slot : {30, 40}) {
    ASSERT_FALSE(iterator.IsEnd());
    EXPECT_EQ((*iterator).second, RID(0, slot));
    ++iterator;
  }
  EXPECT_TRUE(iterator.IsEnd());
  key.SetFromInteger(41);
  EXPECT_TRUE(tree.Begin(key).IsEnd());
  // 叶链跨页和到达 End 后，第六帧可再次分配。
  page_id_t available_id;
  ASSERT_NE(bpm.NewPage(&available_id), nullptr);
  EXPECT_TRUE(bpm.UnpinPage(available_id, false));
  for (auto id : extras) {
    EXPECT_TRUE(bpm.UnpinPage(id, false));
  }
}

TEST(BPlusTreeTests, CascadingSplitPreservesParentLinksWithSixFrames) {
  using KeyType = GenericKey<8>;
  using ValueType = page_id_t;
  for (int internal_capacity : {4, 32, static_cast<int>(INTERNAL_PAGE_SIZE)}) {
    SCOPED_TRACE(internal_capacity);
    auto key_schema = ParseCreateStatement("a bigint");
    GenericComparator<8> comparator(key_schema.get());
    DiskManagerUnlimitedMemory disk;
    BufferPoolManagerInstance bpm(6, &disk);
    const bool physical_capacity = internal_capacity == static_cast<int>(INTERNAL_PAGE_SIZE);
    BPlusTree<GenericKey<8>, RID, GenericComparator<8>> tree("split_pk", &bpm, comparator, physical_capacity ? 2 : 4,
                                                            internal_capacity);
    page_id_t header_id;
    ASSERT_NE(bpm.NewPage(&header_id), nullptr);
    ASSERT_TRUE(bpm.UnpinPage(header_id, true));

    std::vector<uint32_t> keys{10, 20, 30, 40, 50, 60, 1, 2};
    if (internal_capacity == 32) {
      keys.clear();
      for (uint32_t slot = 10; slot <= 620; slot += 10) {
        keys.push_back(slot);
      }
      keys.insert(keys.end(), {1, 2, 3, 4, 5, 6});
    }
    if (physical_capacity) {
      keys.resize(2 * internal_capacity);
      std::iota(keys.begin(), keys.end(), 1);
    }
    GenericKey<8> key;
    for (const auto slot : keys) {
      key.SetFromInteger(slot);
      ASSERT_TRUE(tree.Insert(key, RID(0, slot))) << slot;
    }
    if (internal_capacity == 4) {
      CheckParentLinks(bpm, tree.GetRootPageId(), INVALID_PAGE_ID);
      // 继续分裂左叶，确保容量为 4 的内部页实际发生分裂。
      key.SetFromInteger(0);
      ASSERT_TRUE(tree.Insert(key, RID(0, 0)));
      keys.push_back(0);
      const auto old_root = tree.GetRootPageId();
      page_id_t pinned_id;
      ASSERT_NE(bpm.NewPage(&pinned_id), nullptr);
      key.SetFromInteger(7);
      EXPECT_FALSE(tree.Insert(key, RID(0, 7)));
      EXPECT_EQ(tree.GetRootPageId(), old_root);
      std::vector<RID> result;
      EXPECT_FALSE(tree.GetValue(key, &result));
      CheckParentLinks(bpm, old_root, INVALID_PAGE_ID);
      EXPECT_TRUE(bpm.UnpinPage(pinned_id, false));
      ASSERT_TRUE(tree.Insert(key, RID(0, 7)));
      EXPECT_NE(tree.GetRootPageId(), old_root);
      keys.push_back(7);
    }
    CheckParentLinks(bpm, tree.GetRootPageId(), INVALID_PAGE_ID, 2);
    for (const auto slot : keys) {
      key.SetFromInteger(slot);
      std::vector<RID> result;
      EXPECT_TRUE(tree.GetValue(key, &result)) << slot;
      EXPECT_EQ(result, std::vector<RID>{RID(0, slot)});
    }
  }
}

TEST(BPlusTreeTests, ScansRemainCorrectAfterDeletesAtCapacityThree) {
  auto key_schema = ParseCreateStatement("a bigint");
  GenericComparator<8> comparator(key_schema.get());
  DiskManagerUnlimitedMemory disk;
  BufferPoolManagerInstance bpm(32, &disk);
  BPlusTree<GenericKey<8>, RID, GenericComparator<8>> tree("scan_pk", &bpm, comparator, 3, 3);
  page_id_t header_id;
  ASSERT_NE(bpm.NewPage(&header_id), nullptr);
  ASSERT_TRUE(bpm.UnpinPage(header_id, true));

  GenericKey<8> key;
  const auto scan = [&tree](auto iterator) {
    std::vector<uint32_t> slots;
    for (; iterator != tree.End() && slots.size() <= 20; ++iterator) {
      slots.push_back((*iterator).second.GetSlotNum());
    }
    return slots;
  };
  for (uint32_t slot = 1; slot <= 4; ++slot) {
    key.SetFromInteger(slot);
    ASSERT_TRUE(tree.Insert(key, RID(0, slot)));
  }
  key.SetFromInteger(1);
  tree.Remove(key);
  std::vector<RID> result;
  EXPECT_FALSE(tree.GetValue(key, &result));
  EXPECT_EQ(scan(tree.Begin()), (std::vector<uint32_t>{2, 3, 4}));
  EXPECT_EQ(scan(tree.Begin(key)), (std::vector<uint32_t>{2, 3, 4}));
  key.SetFromInteger(3);
  EXPECT_EQ(scan(tree.Begin(key)), (std::vector<uint32_t>{3, 4}));

  for (uint32_t slot = 5; slot <= 20; ++slot) {
    key.SetFromInteger(slot);
    ASSERT_TRUE(tree.Insert(key, RID(0, slot)));
  }
  CheckParentLinks(bpm, tree.GetRootPageId(), INVALID_PAGE_ID, 2);
  key.SetFromInteger(21);
  EXPECT_TRUE(tree.Begin(key).IsEnd());
  for (uint32_t slot = 2; slot <= 20; ++slot) {
    key.SetFromInteger(slot);
    tree.Remove(key);
    std::vector<uint32_t> expected(20 - slot);
    std::iota(expected.begin(), expected.end(), slot + 1);
    EXPECT_EQ(scan(tree.Begin()), expected) << slot;
    EXPECT_EQ(scan(tree.Begin(key)), expected) << slot;
    if (!expected.empty()) {
      CheckParentLinks(bpm, tree.GetRootPageId(), INVALID_PAGE_ID);
    }
  }
  EXPECT_TRUE(tree.IsEmpty());
  EXPECT_EQ(tree.GetRootPageId(), INVALID_PAGE_ID);
}

TEST(BPlusTreeTests, DeletePreservesKeysWhenSiblingCannotBeFetched) {
  auto key_schema = ParseCreateStatement("a bigint");
  GenericComparator<8> comparator(key_schema.get());
  DiskManagerUnlimitedMemory disk;
  BufferPoolManagerInstance bpm(4, &disk);
  BPlusTree<GenericKey<8>, RID, GenericComparator<8>> tree("delete_pk", &bpm, comparator, 4, 4);
  page_id_t header_id;
  ASSERT_NE(bpm.NewPage(&header_id), nullptr);
  ASSERT_TRUE(bpm.UnpinPage(header_id, true));

  GenericKey<8> key;
  for (uint32_t slot : {10, 20, 30, 40}) {
    key.SetFromInteger(slot);
    ASSERT_TRUE(tree.Insert(key, RID(0, slot)));
  }
  using InternalPage = BPlusTreeInternalPage<GenericKey<8>, page_id_t, GenericComparator<8>>;
  const auto root_id = tree.GetRootPageId();
  Page *root_page = bpm.FetchPage(root_id);
  ASSERT_NE(root_page, nullptr);
  const auto *root = reinterpret_cast<const InternalPage *>(root_page->GetData());
  ASSERT_FALSE(root->IsLeafPage());
  const auto left_id = root->ValueAt(0);
  const auto right_id = root->ValueAt(1);
  ASSERT_NE(bpm.FetchPage(left_id), nullptr);
  page_id_t pinned_ids[2];
  for (auto &id : pinned_ids) {
    ASSERT_NE(bpm.NewPage(&id), nullptr);
  }
  ASSERT_EQ(bpm.FetchPage(right_id), nullptr);
  EXPECT_TRUE(bpm.UnpinPage(left_id, false));
  EXPECT_TRUE(bpm.UnpinPage(root_id, false));

  for (uint32_t slot : {10, 20}) {
    key.SetFromInteger(slot);
    EXPECT_THROW(tree.Remove(key), Exception);
    std::vector<RID> result;
    EXPECT_TRUE(tree.GetValue(key, &result));
    EXPECT_EQ(result, std::vector<RID>{RID(0, slot)});
  }
  for (auto id : pinned_ids) {
    EXPECT_TRUE(bpm.UnpinPage(id, false));
  }
  const auto scan = [&tree] {
    std::vector<uint32_t> slots;
    for (auto iterator = tree.Begin(); !iterator.IsEnd() && slots.size() <= 4; ++iterator) {
      slots.push_back((*iterator).second.GetSlotNum());
    }
    return slots;
  };
  EXPECT_EQ(scan(), (std::vector<uint32_t>{10, 20, 30, 40}));
  for (uint32_t slot : {10, 20}) {
    key.SetFromInteger(slot);
    tree.Remove(key);
    std::vector<RID> result;
    EXPECT_FALSE(tree.GetValue(key, &result));
  }
  EXPECT_EQ(scan(), (std::vector<uint32_t>{30, 40}));
}

TEST(BPlusTreeTests, DeletePreservesLastKeyWhenHeaderCannotBeFetched) {
  auto key_schema = ParseCreateStatement("a bigint");
  GenericComparator<8> comparator(key_schema.get());
  DiskManagerUnlimitedMemory disk;
  BufferPoolManagerInstance bpm(2, &disk);
  BPlusTree<GenericKey<8>, RID, GenericComparator<8>> tree("root_pk", &bpm, comparator, 4, 4);
  page_id_t header_id;
  ASSERT_NE(bpm.NewPage(&header_id), nullptr);
  ASSERT_TRUE(bpm.UnpinPage(header_id, true));
  GenericKey<8> key;
  key.SetFromInteger(7);
  ASSERT_TRUE(tree.Insert(key, RID(0, 7)));
  const auto root_id = tree.GetRootPageId();
  ASSERT_NE(bpm.FetchPage(root_id), nullptr);
  page_id_t pinned_id;
  ASSERT_NE(bpm.NewPage(&pinned_id), nullptr);
  ASSERT_EQ(bpm.FetchPage(header_id), nullptr);

  EXPECT_THROW(tree.Remove(key), Exception);
  EXPECT_FALSE(tree.IsEmpty());
  EXPECT_EQ(tree.GetRootPageId(), root_id);
  std::vector<RID> result;
  EXPECT_TRUE(tree.GetValue(key, &result));
  EXPECT_EQ(result, std::vector<RID>{RID(0, 7)});
  {
    auto iterator = tree.Begin();
    ASSERT_FALSE(iterator.IsEnd());
    EXPECT_EQ((*iterator).second, RID(0, 7));
    EXPECT_TRUE((++iterator).IsEnd());
  }
  EXPECT_TRUE(bpm.UnpinPage(pinned_id, false));
  EXPECT_TRUE(bpm.UnpinPage(root_id, false));
  tree.Remove(key);
  EXPECT_TRUE(tree.IsEmpty());
  EXPECT_TRUE(tree.Begin().IsEnd());
  EXPECT_TRUE(tree.Begin(key).IsEnd());
}

TEST(BPlusTreeTests, DeleteClearsSingletonRootAfterDeferredShrink) {
  auto key_schema = ParseCreateStatement("a bigint");
  GenericComparator<8> comparator(key_schema.get());
  DiskManagerUnlimitedMemory disk;
  BufferPoolManagerInstance bpm(4, &disk);
  BPlusTree<GenericKey<8>, RID, GenericComparator<8>> tree("shrink_pk", &bpm, comparator, 3, 3);
  page_id_t header_id;
  ASSERT_NE(bpm.NewPage(&header_id), nullptr);
  ASSERT_TRUE(bpm.UnpinPage(header_id, true));
  GenericKey<8> key;
  for (uint32_t slot : {1, 2, 3}) {
    key.SetFromInteger(slot);
    ASSERT_TRUE(tree.Insert(key, RID(0, slot)));
  }
  tree.Remove(key);

  using InternalPage = BPlusTreeInternalPage<GenericKey<8>, page_id_t, GenericComparator<8>>;
  const auto initial_root = tree.GetRootPageId();
  Page *root_page = bpm.FetchPage(initial_root);
  ASSERT_NE(root_page, nullptr);
  const auto *root = reinterpret_cast<const InternalPage *>(root_page->GetData());
  ASSERT_FALSE(root->IsLeafPage());
  const auto left_id = root->ValueAt(0);
  const auto right_id = root->ValueAt(1);
  ASSERT_NE(bpm.FetchPage(left_id), nullptr);
  ASSERT_NE(bpm.FetchPage(right_id), nullptr);
  page_id_t pinned_id;
  ASSERT_NE(bpm.NewPage(&pinned_id), nullptr);
  EXPECT_TRUE(bpm.UnpinPage(left_id, false));
  EXPECT_TRUE(bpm.UnpinPage(initial_root, false));
  key.SetFromInteger(1);
  tree.Remove(key);
  EXPECT_EQ(tree.GetRootPageId(), initial_root);
  EXPECT_TRUE(bpm.UnpinPage(pinned_id, false));
  EXPECT_TRUE(bpm.UnpinPage(right_id, false));
  key.SetFromInteger(2);
  tree.Remove(key);
  EXPECT_TRUE(tree.IsEmpty());
  EXPECT_TRUE(tree.Begin().IsEnd());
}

TEST(BPlusTreeTests, RecursiveDeleteUpdatesChildParents) {
  for (bool borrow_from_left : {false, true}) {
    SCOPED_TRACE(borrow_from_left);
    auto key_schema = ParseCreateStatement("a bigint");
    GenericComparator<8> comparator(key_schema.get());
    DiskManagerUnlimitedMemory disk;
    BufferPoolManagerInstance bpm(32, &disk);
    BPlusTree<GenericKey<8>, RID, GenericComparator<8>> tree("internal_pk", &bpm, comparator, 4, 4);
    page_id_t header_id;
    ASSERT_NE(bpm.NewPage(&header_id), nullptr);

    std::vector<int> keys{1, 2, 3, 4, 5, 6, 7, 8};
    const auto extra_keys = borrow_from_left ? std::vector<int>{0, -1, -2, -3} : std::vector<int>{9, 10};
    keys.insert(keys.end(), extra_keys.begin(), extra_keys.end());
    GenericKey<8> key;
    std::map<int, RID> expected;
    for (int value : keys) {
      key.SetFromInteger(value);
      const RID rid(1, static_cast<uint32_t>(value + 1));
      ASSERT_TRUE(tree.Insert(key, rid));
      expected.emplace(value, rid);
    }

    if (borrow_from_left) {
      // 将右侧内部页降为两个孩子，并让右侧两叶都处于最小占用。
      for (int value : {7, 8}) {
        key.SetFromInteger(value);
        tree.Remove(key);
        expected.erase(value);
      }
    }
    const auto initial_root = tree.GetRootPageId();
    const auto delete_keys = borrow_from_left ? std::vector<int>{3, -3} : std::vector<int>{1, 7};
    // 第一次叶合并迫使内部页向兄弟借位，第二次触发内部页合并和根缩减。
    for (int value : delete_keys) {
      SCOPED_TRACE(value);
      key.SetFromInteger(value);
      tree.Remove(key);
      expected.erase(value);
      std::vector<RID> result;
      EXPECT_FALSE(tree.GetValue(key, &result));
      CheckParentLinks(bpm, tree.GetRootPageId(), INVALID_PAGE_ID);
      auto iterator = tree.Begin();
      for (const auto &[expected_key, expected_rid] : expected) {
        key.SetFromInteger(expected_key);
        result.clear();
        ASSERT_TRUE(tree.GetValue(key, &result));
        EXPECT_EQ(result, std::vector<RID>{expected_rid});
        ASSERT_FALSE(iterator.IsEnd());
        auto scanned_key = (*iterator).first;
        EXPECT_EQ(comparator(scanned_key, key), 0);
        EXPECT_EQ((*iterator).second, expected_rid);
        ++iterator;
      }
      EXPECT_TRUE(iterator.IsEnd());
      const auto root_id = tree.GetRootPageId();
      EXPECT_EQ(root_id == initial_root, value == delete_keys.front());
      if (value == delete_keys.front()) {
        using InternalPage = BPlusTreeInternalPage<GenericKey<8>, page_id_t, GenericComparator<8>>;
        Page *page = bpm.FetchPage(root_id);
        ASSERT_NE(page, nullptr);
        const auto *root = reinterpret_cast<const InternalPage *>(page->GetData());
        EXPECT_FALSE(root->IsLeafPage());
        EXPECT_EQ(root->GetSize(), 2);
        const auto separator = root->KeyAt(1);
        EXPECT_TRUE(bpm.UnpinPage(root_id, false));
        key.SetFromInteger(borrow_from_left ? 1 : 7);
        EXPECT_EQ(comparator(separator, key), 0);
      }
    }
    EXPECT_TRUE(bpm.UnpinPage(header_id, true));
  }
}
}  // namespace bustub
