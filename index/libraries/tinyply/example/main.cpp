#include <sstream>
#include <tinyply.h>

int main() {
    std::istringstream text("ply\nformat ascii 1.0\nelement vertex 0\nproperty float x\nend_header\n");
    tinyply::PlyFile file;
    return file.parse_header(text) && file.get_elements().size() == 1 ? 0 : 1;
}
