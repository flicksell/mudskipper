#include <msdfgen.h>
#include <msdfgen-ext.h>

int main() {
    msdfgen::Shape shape;
    shape.addContour().addEdge(msdfgen::EdgeHolder(msdfgen::Point2(0, 0), msdfgen::Point2(1, 1)));
    msdfgen::FreetypeHandle* freetype = msdfgen::initializeFreetype();
    if (!freetype) return 1;
    msdfgen::deinitializeFreetype(freetype);
    return shape.edgeCount() == 1 ? 0 : 1;
}
