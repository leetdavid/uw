// Copyright 2026 The uw Authors. All rights reserved.

#include "uw/components/look/icon_color.h"

#include <optional>

#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "third_party/skia/include/core/SkColor.h"
#include "third_party/skia/include/core/SkRect.h"
#include "uw/components/look/tint.h"

namespace uw {
namespace {

constexpr SkColor kRed = SkColorSetRGB(0xF0, 0x3A, 0x44);

// A 16px icon: a square of `shape` on a clear ground, with a square of `mark`
// in it.
SkBitmap Icon(SkColor shape, SkColor mark) {
  SkBitmap icon;
  icon.allocN32Pixels(16, 16);
  icon.eraseColor(SK_ColorTRANSPARENT);
  icon.erase(shape, SkIRect::MakeXYWH(1, 1, 14, 14));
  icon.erase(mark, SkIRect::MakeXYWH(5, 5, 6, 6));
  return icon;
}

TEST(IconColorTest, IsTheColorTheIconHasMostOf) {
  EXPECT_EQ(IconColor(Icon(kRed, SK_ColorBLUE)), kRed);
}

TEST(IconColorTest, AColoredMarkWinsOverWhite) {
  EXPECT_EQ(IconColor(Icon(SK_ColorWHITE, kRed)), kRed);
}

TEST(IconColorTest, BlackWhiteAndGrayAreNoColor) {
  EXPECT_EQ(IconColor(Icon(SK_ColorBLACK, SK_ColorWHITE)), std::nullopt);
  EXPECT_EQ(IconColor(Icon(SK_ColorWHITE, SK_ColorBLACK)), std::nullopt);
  EXPECT_EQ(IconColor(Icon(SK_ColorGRAY, SK_ColorGRAY)), std::nullopt);
}

TEST(IconColorTest, ADarkColorIsMadeLighter) {
  constexpr SkColor kNavy = SkColorSetRGB(0x10, 0x18, 0x60);
  const std::optional<SkColor> color = IconColor(Icon(kNavy, SK_ColorWHITE));
  ASSERT_TRUE(color);
  EXPECT_NEAR(OklchOf(*color).l, 0.5f, 0.02f);
  EXPECT_NEAR(OklchOf(*color).h, OklchOf(kNavy).h, 3);
}

TEST(IconColorTest, NoIconIsNoColor) {
  EXPECT_EQ(IconColor(SkBitmap()), std::nullopt);
}

}  // namespace
}  // namespace uw
