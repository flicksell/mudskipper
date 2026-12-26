#include <opencv2/core.hpp>

int main() {
    cv::Mat m(2, 2, CV_8UC1);
    return m.rows == 2 ? 0 : 1;
}
