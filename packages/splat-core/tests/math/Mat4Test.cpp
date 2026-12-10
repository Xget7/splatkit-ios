#include "splat/math/Mat4.h"

#include <gtest/gtest.h>

#include <cmath>
#include <limits>

namespace splat {
namespace {

TEST(Mat4, TranslationMovesPoints) {
  auto p = Mat4::translation({1, 2, 3}) * std::array<float, 4>{1, 1, 1, 1};
  EXPECT_FLOAT_EQ(p[0], 2);
  EXPECT_FLOAT_EQ(p[1], 3);
  EXPECT_FLOAT_EQ(p[2], 4);
}

TEST(Mat4, RotationAboutYTurnsForwardToLeft) {
  // Looking down -Z and yawing 90 degrees to the left (counter clockwise seen from above)
  // must turn -Z into -X.
  auto v =
      Mat4::rotation(static_cast<float>(M_PI / 2), {0, 1, 0}) * std::array<float, 4>{0, 0, -1, 0};
  EXPECT_NEAR(v[0], -1, 1e-6);
  EXPECT_NEAR(v[2], 0, 1e-6);
}

TEST(Mat4, QuaternionRotationMatchesAxisAngle) {
  const float angle = 0.7f;
  const Vec3 axis = {1.0f / 3.0f, 2.0f / 3.0f, 2.0f / 3.0f};
  const float s = std::sin(angle / 2);
  const std::array<float, 4> q = {axis.x * s, axis.y * s, axis.z * s, std::cos(angle / 2)};
  const Mat4 fromQuaternion = Mat4::rotation(q);
  const Mat4 fromAxisAngle = Mat4::rotation(angle, axis);
  for (int r = 0; r < 4; ++r)
    for (int c = 0; c < 4; ++c) EXPECT_NEAR(fromQuaternion.at(r, c), fromAxisAngle.at(r, c), 1e-6);
}

TEST(Mat4, PerspectiveMapsNearToZeroAndFarToOne) {
  const Mat4 p = Mat4::perspective(1.0f, 1.5f, 0.1f, 100.0f);
  auto n = p * std::array<float, 4>{0, 0, -0.1f, 1};
  auto f = p * std::array<float, 4>{0, 0, -100.0f, 1};
  EXPECT_NEAR(n[2] / n[3], 0, 1e-6);
  EXPECT_NEAR(f[2] / f[3], 1, 1e-5);
}

// An infinite far plane is the limit of the finite matrix: finite entries, near still at 0,
// every depth beyond it inside [0, 1), and near read back as p[3][2] / p[2][2].
TEST(Mat4, PerspectiveWithAnInfiniteFarPlaneKeepsEveryDepthBeyondNear) {
  const Mat4 p = Mat4::perspective(1.0f, 1.5f, 0.1f, std::numeric_limits<float>::infinity());
  for (const float value : p.m) EXPECT_TRUE(std::isfinite(value));
  EXPECT_FLOAT_EQ(p.at(2, 3) / p.at(2, 2), 0.1f);
  auto n = p * std::array<float, 4>{0, 0, -0.1f, 1};
  EXPECT_NEAR(n[2] / n[3], 0, 1e-6);
  for (const float depth : {1.0f, 300.0f, 1e6f, 1e30f}) {
    auto d = p * std::array<float, 4>{0, 0, -depth, 1};
    EXPECT_GE(d[2], 0) << depth;
    EXPECT_LE(d[2], d[3]) << depth;
  }
}

TEST(Mat4, RigidInverseUndoesRotationAndTranslation) {
  const Mat4 t = Mat4::translation({3, -1, 2}) * Mat4::rotation(0.7f, {0, 1, 0});
  Mat4 id = t * t.rigidInverse();
  for (int r = 0; r < 4; ++r)
    for (int c = 0; c < 4; ++c) EXPECT_NEAR(id.at(r, c), r == c ? 1 : 0, 1e-5);
}

}  // namespace
}  // namespace splat
