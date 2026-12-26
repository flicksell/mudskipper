#include <mikktspace.h>

int main() {
    SMikkTSpaceInterface mesh = {};
    mesh.m_getNumFaces = [](const SMikkTSpaceContext*) { return 0; };
    mesh.m_getNumVerticesOfFace = [](const SMikkTSpaceContext*, const int) { return 3; };
    mesh.m_getPosition = [](const SMikkTSpaceContext*, float*, const int, const int) {};
    mesh.m_getNormal = [](const SMikkTSpaceContext*, float*, const int, const int) {};
    mesh.m_getTexCoord = [](const SMikkTSpaceContext*, float*, const int, const int) {};
    mesh.m_setTSpaceBasic = [](const SMikkTSpaceContext*, const float*, const float, const int, const int) {};
    SMikkTSpaceContext context = {&mesh, nullptr};
    return genTangSpaceDefault(&context) ? 1 : 0;
}
