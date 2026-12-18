#include <tesseract/baseapi.h>

int main() {
    return tesseract::TessBaseAPI::Version() != nullptr ? 0 : 1;
}
