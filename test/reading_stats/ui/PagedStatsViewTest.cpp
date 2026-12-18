#include <gtest/gtest.h>

#include <type_traits>

#include "PagedStatsView.h"

namespace {

using readingstats::PagedStatsView;
using readingstats::splitPages;

// The view owns no heap memory, so a repaint cannot free or allocate. A trivial
// destructor and a bounded size keep that true if someone adds a member.
static_assert(std::is_trivially_destructible_v<PagedStatsView>);
static_assert(sizeof(PagedStatsView) < 2800, "the view lives inside its activity");

TEST(SplitPagesTest, ItemsThatFillAPageExactlyStayTogether) {
  const uint16_t heights[] = {50, 50, 50};
  uint8_t starts[3];
  EXPECT_EQ(1, splitPages(heights, 2, 100, starts));
  EXPECT_EQ(0, starts[0]);
}

TEST(SplitPagesTest, NextItemAfterAFullPageStartsPageTwo) {
  const uint16_t heights[] = {50, 50, 10};
  uint8_t starts[3];
  EXPECT_EQ(2, splitPages(heights, 3, 100, starts));
  EXPECT_EQ(0, starts[0]);
  EXPECT_EQ(2, starts[1]);
}

TEST(SplitPagesTest, LastPageHoldsTheRemainder) {
  const uint16_t heights[] = {40, 40, 40, 40, 40};
  uint8_t starts[5];
  EXPECT_EQ(3, splitPages(heights, 5, 100, starts));
  EXPECT_EQ(0, starts[0]);
  EXPECT_EQ(2, starts[1]);
  EXPECT_EQ(4, starts[2]);
}

TEST(SplitPagesTest, ItemTallerThanThePageGetsItsOwnPage) {
  const uint16_t heights[] = {30, 300, 30};
  uint8_t starts[3];
  EXPECT_EQ(3, splitPages(heights, 3, 100, starts));
  EXPECT_EQ(0, starts[0]);
  EXPECT_EQ(1, starts[1]);
  EXPECT_EQ(2, starts[2]);
}

TEST(SplitPagesTest, TallFirstItemDoesNotLeaveAnEmptyPage) {
  const uint16_t heights[] = {300, 30};
  uint8_t starts[2];
  EXPECT_EQ(2, splitPages(heights, 2, 100, starts));
  EXPECT_EQ(0, starts[0]);
  EXPECT_EQ(1, starts[1]);
}

TEST(SplitPagesTest, NoItemsIsOnePageStartingAtZero) {
  uint8_t starts[1] = {9};
  EXPECT_EQ(1, splitPages(nullptr, 0, 100, starts));
  EXPECT_EQ(0, starts[0]);
}

TEST(SplitPagesTest, PageStartsStrictlyIncrease) {
  uint16_t heights[PagedStatsView::kMaxItems];
  for (uint8_t i = 0; i < PagedStatsView::kMaxItems; ++i) heights[i] = 20 + (i * 37) % 90;
  uint8_t starts[PagedStatsView::kMaxItems];
  const uint8_t pages = splitPages(heights, PagedStatsView::kMaxItems, 100, starts);
  ASSERT_GT(pages, 1);
  for (uint8_t p = 1; p < pages; ++p) EXPECT_GT(starts[p], starts[p - 1]);
}

}  // namespace
