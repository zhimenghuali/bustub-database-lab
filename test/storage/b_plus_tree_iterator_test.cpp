//===----------------------------------------------------------------------===//
//
//                         BusTub
//
// b_plus_tree_iterator_test.cpp
//
// Identification: test/storage/b_plus_tree_iterator_test.cpp
//
// Copyright (c) 2015-2021, Carnegie Mellon University Database Group
//
//===----------------------------------------------------------------------===//

#include <array>
#include <cstdint>

#include "buffer/buffer_pool_manager_instance.h"
#include "catalog/column.h"
#include "catalog/schema.h"
#include "common/exception.h"
#include "gtest/gtest.h"
#include "storage/disk/disk_manager_memory.h"
#include "storage/index/b_plus_tree.h"

namespace bustub {

class BPlusTreeIteratorTest : public testing::Test {
 protected:
  void SetUp() override {
    page_id_t header_id = INVALID_PAGE_ID;
    ASSERT_NE(bpm_.NewPage(&header_id), nullptr);
    ASSERT_EQ(header_id, HEADER_PAGE_ID);
    ASSERT_TRUE(bpm_.UnpinPage(header_id, true));

    for (uint32_t key = 1; key <= 4; ++key) {
      GenericKey<8> index_key;
      index_key.SetFromInteger(key);
      ASSERT_TRUE(tree_.Insert(index_key, RID(0, key)));
    }

    const auto root_id = tree_.GetRootPageId();
    auto *root = bpm_.FetchPage(root_id);
    ASSERT_NE(root, nullptr);
    EXPECT_FALSE(reinterpret_cast<const BPlusTreePage *>(root->GetData())->IsLeafPage());
    ASSERT_TRUE(bpm_.UnpinPage(root_id, false));
  }

  Schema key_schema_{{Column("a", TypeId::BIGINT)}};
  GenericComparator<8> comparator_{&key_schema_};
  DiskManagerUnlimitedMemory disk_;
  BufferPoolManagerInstance bpm_{4, &disk_};
  BPlusTree<GenericKey<8>, RID, GenericComparator<8>> tree_{"iterator_pk", &bpm_, comparator_, 4, 4};
};

TEST_F(BPlusTreeIteratorTest, LeafFetchFailureKeepsPosition) {
  auto first = tree_.Begin();
  auto iterator = first;
  ASSERT_FALSE(first.IsEnd());
  ASSERT_FALSE((++iterator).IsEnd());
  ASSERT_EQ((*iterator).second, RID(0, 2));
  EXPECT_NE(first, iterator);

  // first 继续 pin 住首叶，其余三个帧也保持 pin。
  std::array<page_id_t, 3> pinned_ids{};
  for (auto &page_id : pinned_ids) {
    ASSERT_NE(bpm_.NewPage(&page_id), nullptr);
  }
  page_id_t extra_id = INVALID_PAGE_ID;
  ASSERT_EQ(bpm_.NewPage(&extra_id), nullptr);

  try {
    ++iterator;
    ADD_FAILURE() << "缓冲池耗尽时跨叶应抛出 OUT_OF_MEMORY";
  } catch (const Exception &exception) {
    EXPECT_EQ(exception.GetType(), ExceptionType::OUT_OF_MEMORY);
  }
  EXPECT_NE(iterator, tree_.End());
  ASSERT_FALSE(iterator.IsEnd());
  {
    auto saved = iterator;
    ASSERT_FALSE(saved.IsEnd());
    EXPECT_EQ((*saved).second, RID(0, 2));
    EXPECT_EQ(saved, iterator);
  }
  EXPECT_EQ((*first).second, RID(0, 1));

  ASSERT_TRUE(bpm_.UnpinPage(pinned_ids.front(), false));
  for (uint32_t key = 3; key <= 4; ++key) {
    ASSERT_FALSE((++iterator).IsEnd());
    EXPECT_EQ((*iterator).second, RID(0, key));
  }
  EXPECT_TRUE((++iterator).IsEnd());
  EXPECT_EQ(iterator, tree_.End());
  EXPECT_TRUE(bpm_.UnpinPage(pinned_ids[1], false));
  EXPECT_TRUE(bpm_.UnpinPage(pinned_ids[2], false));
}

TEST_F(BPlusTreeIteratorTest, CrossesLeavesWithOneAvailableFrame) {
  auto iterator = tree_.Begin();
  std::array<page_id_t, 3> pinned_ids{};
  for (auto &page_id : pinned_ids) {
    ASSERT_NE(bpm_.NewPage(&page_id), nullptr);
  }
  page_id_t extra_id = INVALID_PAGE_ID;
  ASSERT_EQ(bpm_.NewPage(&extra_id), nullptr);

  // 跨叶时唯一可复用的帧由 iterator 持有。
  for (uint32_t key = 1; key <= 4; ++key) {
    ASSERT_FALSE(iterator.IsEnd());
    EXPECT_EQ((*iterator).second, RID(0, key));
    ++iterator;
  }
  EXPECT_TRUE(iterator.IsEnd());
  EXPECT_EQ(iterator, tree_.End());
  for (auto page_id : pinned_ids) {
    EXPECT_TRUE(bpm_.UnpinPage(page_id, false));
  }
}

}  // namespace bustub
