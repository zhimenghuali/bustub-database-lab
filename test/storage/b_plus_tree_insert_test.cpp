//===----------------------------------------------------------------------===//
//
//                         BusTub
//
// b_plus_tree_insert_test.cpp
//
// Identification: test/storage/b_plus_tree_insert_test.cpp
//
// Copyright (c) 2015-2021, Carnegie Mellon University Database Group
//
//===----------------------------------------------------------------------===//
/**
 * grading_b_plus_tree_checkpoint_1_test.cpp
 */
#include <algorithm>
#include <cstdio>
#include <random>
#include <utility>
#include "test_util.h"  // NOLINT

#include "buffer/buffer_pool_manager_instance.h"
#include "gtest/gtest.h"
#include "storage/disk/disk_manager_memory.h"
#include "storage/index/b_plus_tree.h"

namespace bustub {
/*
 * Score: 20
 * Description: Insert a set of keys range from 1 to 5 in the
 * increasing order. Check whether the key-value pair is valid
 * using GetValue
 */
TEST(BPlusTreeConcurrentTestC1, InsertTest1) {
  // create KeyComparator and index schema
  auto key_schema = ParseCreateStatement("a bigint");
  GenericComparator<8> comparator(key_schema.get());

  DiskManager *disk_manager = new DiskManager("test.db");
  BufferPoolManager *bpm = new BufferPoolManagerInstance(50, disk_manager);
  // create b+ tree
  BPlusTree<GenericKey<8>, RID, GenericComparator<8>> tree("foo_pk", bpm, comparator);
  GenericKey<8> index_key;
  RID rid;
  // create transaction
  Transaction *transaction = new Transaction(0);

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

  bpm->UnpinPage(HEADER_PAGE_ID, true);
  delete transaction;
  delete disk_manager;
  delete bpm;
  remove("test.db");
  remove("test.log");
}

/*
 * Score: 30
 * Description: Insert a set of keys range from 1 to 5 in
 * a reversed order. Check whether the key-value pair is valid
 * using GetValue
 */
TEST(BPlusTreeConcurrentTestC1, InsertTest2) {
  // create KeyComparator and index schema
  auto key_schema = ParseCreateStatement("a bigint");
  GenericComparator<8> comparator(key_schema.get());

  DiskManager *disk_manager = new DiskManager("test.db");
  BufferPoolManager *bpm = new BufferPoolManagerInstance(50, disk_manager);
  // create b+ tree
  BPlusTree<GenericKey<8>, RID, GenericComparator<8>> tree("foo_pk", bpm, comparator);
  GenericKey<8> index_key;
  RID rid;
  // create transaction
  Transaction *transaction = new Transaction(0);

  // create and fetch header_page
  page_id_t page_id;
  auto header_page = bpm->NewPage(&page_id);
  (void)header_page;

  std::vector<int64_t> keys = {5, 4, 3, 2, 1};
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

  bpm->UnpinPage(HEADER_PAGE_ID, true);
  delete transaction;
  delete disk_manager;
  delete bpm;
  remove("test.db");
  remove("test.log");
}

/*
 * Score: 30
 * Description: Insert a set of keys range from 1 to 10000 in
 * a random order. Check whether the key-value pair is valid
 * using GetValue
 */
TEST(BPlusTreeConcurrentTestC1, ScaleTestC1) {
  // create KeyComparator and index schema
  auto key_schema = ParseCreateStatement("a bigint");
  GenericComparator<8> comparator(key_schema.get());

  DiskManager *disk_manager = new DiskManager("test.db");
  BufferPoolManager *bpm = new BufferPoolManagerInstance(5, disk_manager);
  // create b+ tree
  BPlusTree<GenericKey<8>, RID, GenericComparator<8>> tree("foo_pk", bpm, comparator);
  GenericKey<8> index_key;
  RID rid;
  // create transaction
  Transaction *transaction = new Transaction(0);
  // create and fetch header_page
  page_id_t page_id;
  auto header_page = bpm->NewPage(&page_id);
  (void)header_page;

  int64_t scale = 10000;
  std::vector<int64_t> keys;
  for (int64_t key = 1; key < scale; key++) {
    keys.push_back(key);
  }

  // randomized the insertion order
  auto rng = std::default_random_engine{};
  std::shuffle(keys.begin(), keys.end(), rng);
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

  for (auto key : keys) {
    index_key.SetFromInteger(key);
    tree.Remove(index_key, transaction);
  }

  for (auto key : keys) {
    int64_t value = key & 0xFFFFFFFF;
    rid.Set(static_cast<int32_t>(key >> 32), value);
    index_key.SetFromInteger(key);
    tree.Insert(index_key, rid, transaction);
  }
  for (auto key : keys) {
    rids.clear();
    index_key.SetFromInteger(key);
    tree.GetValue(index_key, &rids);
    EXPECT_EQ(rids.size(), 1);

    int64_t value = key & 0xFFFFFFFF;
    EXPECT_EQ(rids[0].GetSlotNum(), value);
  }

  bpm->UnpinPage(HEADER_PAGE_ID, true);
  delete transaction;
  delete disk_manager;
  delete bpm;
  remove("test.db");
  remove("test.log");
}

TEST(BPlusTreeConcurrentTestC1, IteratorReleasesPageOnEarlyExit) {
  auto key_schema = ParseCreateStatement("a bigint");
  GenericComparator<8> comparator(key_schema.get());
  DiskManagerUnlimitedMemory disk;
  BufferPoolManagerInstance bpm(2, &disk);
  BPlusTree<GenericKey<8>, RID, GenericComparator<8>> tree("iterator_pk", &bpm, comparator);
  page_id_t header_id;
  ASSERT_NE(bpm.NewPage(&header_id), nullptr);
  ASSERT_EQ(header_id, HEADER_PAGE_ID);

  GenericKey<8> key;
  key.SetFromInteger(10);
  ASSERT_TRUE(tree.Insert(key, RID(1, 10)));
  {
    auto iterator = tree.Begin();
    ASSERT_FALSE(iterator.IsEnd());
    EXPECT_EQ((*iterator).second, RID(1, 10));
  }

  page_id_t page_id = INVALID_PAGE_ID;
  ASSERT_NE(bpm.NewPage(&page_id), nullptr);
  EXPECT_TRUE(bpm.UnpinPage(page_id, false));
  EXPECT_TRUE(bpm.UnpinPage(header_id, true));
}

TEST(BPlusTreeConcurrentTestC1, IteratorCopiesKeepIndependentPins) {
  auto key_schema = ParseCreateStatement("a bigint");
  GenericComparator<8> comparator(key_schema.get());
  DiskManagerUnlimitedMemory disk;
  BufferPoolManagerInstance bpm(2, &disk);
  BPlusTree<GenericKey<8>, RID, GenericComparator<8>> tree("iterator_pk", &bpm, comparator);
  page_id_t header_id;
  ASSERT_NE(bpm.NewPage(&header_id), nullptr);

  GenericKey<8> key;
  key.SetFromInteger(10);
  ASSERT_TRUE(tree.Insert(key, RID(1, 10)));
  Page *root = bpm.FetchPage(tree.GetRootPageId());
  ASSERT_NE(root, nullptr);
  {
    auto iterator = tree.Begin(key);
    auto copy = iterator;
    auto assigned = tree.Begin();
    assigned = copy;
    auto moved = std::move(copy);
    EXPECT_TRUE(copy.IsEnd());
    assigned = std::move(moved);
    EXPECT_TRUE(moved.IsEnd());
    EXPECT_EQ(root->GetPinCount(), 3);

    ++iterator;
    EXPECT_TRUE(iterator.IsEnd());
    ASSERT_FALSE(assigned.IsEnd());
    EXPECT_EQ((*assigned).second, RID(1, 10));
    EXPECT_EQ(root->GetPinCount(), 2);
  }
  EXPECT_EQ(root->GetPinCount(), 1);
  EXPECT_TRUE(bpm.UnpinPage(root->GetPageId(), false));
  EXPECT_TRUE(bpm.UnpinPage(header_id, true));
}

TEST(BPlusTreeConcurrentTestC1, SplitAllocationFailureLeavesTreeIntact) {
  for (size_t pool_size : {2U, 3U}) {
    SCOPED_TRACE(pool_size);
    auto key_schema = ParseCreateStatement("a bigint");
    GenericComparator<8> comparator(key_schema.get());
    DiskManagerUnlimitedMemory disk;
    BufferPoolManagerInstance bpm(pool_size, &disk);
    BPlusTree<GenericKey<8>, RID, GenericComparator<8>> tree("split_pk", &bpm, comparator, 2, 4);
    page_id_t header_id;
    ASSERT_NE(bpm.NewPage(&header_id), nullptr);
    ASSERT_TRUE(bpm.UnpinPage(header_id, true));

    GenericKey<8> first_key;
    GenericKey<8> second_key;
    first_key.SetFromInteger(1);
    second_key.SetFromInteger(2);
    ASSERT_TRUE(tree.Insert(first_key, RID(0, 1)));
    const auto root_id = tree.GetRootPageId();
    EXPECT_FALSE(tree.Insert(second_key, RID(0, 2)));
    EXPECT_EQ(tree.GetRootPageId(), root_id);
    std::vector<RID> result;
    EXPECT_FALSE(tree.GetValue(second_key, &result));
    EXPECT_TRUE(tree.GetValue(first_key, &result));
    EXPECT_EQ(result, std::vector<RID>{RID(0, 1)});

    auto iterator = tree.Begin();
    ASSERT_FALSE(iterator.IsEnd());
    EXPECT_EQ((*iterator).second, RID(0, 1));
    EXPECT_TRUE((++iterator).IsEnd());
    Page *page = bpm.FetchPage(root_id);
    ASSERT_NE(page, nullptr);
    EXPECT_EQ(page->GetPinCount(), 1);
    EXPECT_TRUE(bpm.UnpinPage(root_id, false));
  }
}

TEST(BPlusTreeConcurrentTestC1, HeaderTracksRootAfterReinsertingIntoEmptyTree) {
  auto key_schema = ParseCreateStatement("a bigint");
  GenericComparator<8> comparator(key_schema.get());
  DiskManagerUnlimitedMemory disk;
  BufferPoolManagerInstance bpm(8, &disk);
  BPlusTree<GenericKey<8>, RID, GenericComparator<8>> tree("header_pk", &bpm, comparator);
  page_id_t header_id;
  auto *header = static_cast<HeaderPage *>(bpm.NewPage(&header_id));
  ASSERT_NE(header, nullptr);
  ASSERT_EQ(header_id, HEADER_PAGE_ID);

  GenericKey<8> key;
  key.SetFromInteger(1);
  ASSERT_TRUE(tree.Insert(key, RID(0, 1)));
  page_id_t header_root_id;
  ASSERT_TRUE(header->GetRootId("header_pk", &header_root_id));
  EXPECT_EQ(header_root_id, tree.GetRootPageId());
  tree.Remove(key);
  ASSERT_TRUE(tree.IsEmpty());
  ASSERT_TRUE(header->GetRootId("header_pk", &header_root_id));
  EXPECT_EQ(header_root_id, INVALID_PAGE_ID);

  key.SetFromInteger(2);
  ASSERT_TRUE(tree.Insert(key, RID(0, 2)));
  ASSERT_TRUE(header->GetRootId("header_pk", &header_root_id));
  EXPECT_EQ(header_root_id, tree.GetRootPageId());
  EXPECT_EQ(header->GetRecordCount(), 1);
  EXPECT_TRUE(bpm.UnpinPage(header_id, false));
}

TEST(BPlusTreeConcurrentTestC1, UnmodifiedOperationsDoNotDirtyPages) {
  auto key_schema = ParseCreateStatement("a bigint");
  GenericComparator<8> comparator(key_schema.get());
  DiskManagerUnlimitedMemory disk;
  BufferPoolManagerInstance bpm(3, &disk);
  BPlusTree<GenericKey<8>, RID, GenericComparator<8>> tree("dirty_pk", &bpm, comparator, 2, 4);

  page_id_t header_id = INVALID_PAGE_ID;
  ASSERT_NE(bpm.NewPage(&header_id), nullptr);
  ASSERT_EQ(header_id, HEADER_PAGE_ID);
  ASSERT_TRUE(bpm.UnpinPage(header_id, true));

  GenericKey<8> existing_key;
  GenericKey<8> split_key;
  GenericKey<8> missing_key;
  existing_key.SetFromInteger(1);
  split_key.SetFromInteger(2);
  missing_key.SetFromInteger(99);

  ASSERT_TRUE(tree.Insert(existing_key, RID(0, 1)));
  const auto root_id = tree.GetRootPageId();
  bpm.FlushAllPages();

  auto check_root_clean = [&]() {
    Page *root_page = bpm.FetchPage(root_id);
    ASSERT_NE(root_page, nullptr);
    EXPECT_FALSE(root_page->IsDirty());
    EXPECT_TRUE(bpm.UnpinPage(root_id, false));
  };

  check_root_clean();

  // Duplicate insert should not mark the leaf page dirty.
  EXPECT_FALSE(tree.Insert(existing_key, RID(0, 1)));
  check_root_clean();

  // Deleting a non-existent key should not mark the leaf page dirty.
  tree.Remove(missing_key);
  check_root_clean();

  // Split allocation failure before editing the tree should not mark the leaf page dirty.
  EXPECT_FALSE(tree.Insert(split_key, RID(0, 2)));
  check_root_clean();
}
}  // namespace bustub
