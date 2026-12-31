// Copyright 2026 The uw Authors. All rights reserved.

#include "uw/components/look/squircle.h"

#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/skia/include/core/SkPath.h"
#include "third_party/skia/include/core/SkRect.h"

namespace uw {
namespace {

TEST(SquircleTest, FillsItsBounds) {
  const SkRect tile = SkRect::MakeXYWH(3, 5, 33, 36);
  EXPECT_EQ(Squircle(tile).computeTightBounds(), tile);
}

// A circle in a 36px square passes 5.3px in from each corner, and a square
// passes through it.
TEST(SquircleTest, IsBetweenACircleAndASquare) {
  const SkPath tile = Squircle(SkRect::MakeWH(36, 36));
  EXPECT_FALSE(tile.contains(1, 1));
  EXPECT_FALSE(tile.contains(35, 35));
  EXPECT_TRUE(tile.contains(4.6f, 4.6f));
  EXPECT_TRUE(tile.contains(31.4f, 31.4f));
}

TEST(SquircleTest, HasFourEvenCorners) {
  const SkPath tile = Squircle(SkRect::MakeWH(36, 36));
  for (float in : {3.6f, 4.6f}) {
    const bool inside = tile.contains(in, in);
    EXPECT_EQ(inside, in > 4);
    EXPECT_EQ(tile.contains(36 - in, in), inside);
    EXPECT_EQ(tile.contains(in, 36 - in), inside);
    EXPECT_EQ(tile.contains(36 - in, 36 - in), inside);
  }
}

// The box around two rows keeps the corners of a tile, with straight sides.
TEST(SquircleTest, ATallShapeKeepsStraightSides) {
  const SkPath box = Squircle(SkRect::MakeWH(218, 140));
  EXPECT_TRUE(box.contains(0.2f, 30));
  EXPECT_TRUE(box.contains(0.2f, 110));
}

TEST(SquircleTest, ScalesWithTheScreen) {
  const SkPath box = Squircle(SkRect::MakeWH(218, 140));
  const SkPath sharp = Squircle(SkRect::MakeWH(436, 280), 2);
  for (float x : {1.0f, 3.0f, 5.0f, 8.0f}) {
    for (float y : {1.0f, 3.0f, 5.0f, 8.0f}) {
      EXPECT_EQ(box.contains(x, y), sharp.contains(2 * x, 2 * y))
          << x << ", " << y;
    }
  }
}

}  // namespace
}  // namespace uw
