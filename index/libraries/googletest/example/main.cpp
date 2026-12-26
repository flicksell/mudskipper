#include <gtest/gtest.h>

int main() {
    int argc = 1;
    char arg0[] = "corpus";
    char *argv[] = {arg0, nullptr};
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
