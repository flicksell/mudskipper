#include <tiny_obj_loader.h>

int main() {
    tinyobj::ObjReader reader;
    bool ok = reader.ParseFromString("v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n", "");
    return ok && reader.GetAttrib().vertices.size() == 9 ? 0 : 1;
}
