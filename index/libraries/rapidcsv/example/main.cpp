#include <sstream>
#include <rapidcsv.h>

int main() {
    std::istringstream text("a,b\n1,2\n");
    rapidcsv::Document doc(text);
    return doc.GetCell<int>("b", 0) == 2 ? 0 : 1;
}
