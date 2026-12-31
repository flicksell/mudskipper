#include <stdexcept>

#include <gtest/gtest.h>

#include <heat/rod.hpp>

TEST(Rod, WithoutASourceIsAStraightLine) {
  const Eigen::VectorXd rod = heat::steady(4, 0, 100, 0);
  ASSERT_EQ(rod.size(), 3);
  EXPECT_NEAR(rod(0), 25, 1e-9);
  EXPECT_NEAR(rod(2), 75, 1e-9);
}

TEST(Rod, BothSolversAgree) {
  EXPECT_TRUE(heat::steady(64, 20, 80, 400).isApprox(heat::steady_dense(64, 20, 80, 400), 1e-9));
}

TEST(Rod, NeedsTwoCells) { EXPECT_THROW(heat::steady(1, 0, 0, 0), std::invalid_argument); }
