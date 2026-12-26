#include <opensubdiv/far/topologyDescriptor.h>
#include <opensubdiv/osd/cpuVertexBuffer.h>

int main() {
    using namespace OpenSubdiv;
    int sizes[] = {4};
    int corners[] = {0, 1, 2, 3};
    Far::TopologyDescriptor quad;
    quad.numVertices = 4;
    quad.numFaces = 1;
    quad.numVertsPerFace = sizes;
    quad.vertIndicesPerFace = corners;
    using Factory = Far::TopologyRefinerFactory<Far::TopologyDescriptor>;
    Far::TopologyRefiner* refiner = Factory::Create(quad, Factory::Options(Sdc::SCHEME_CATMARK, Sdc::Options()));
    refiner->RefineUniform(Far::TopologyRefiner::UniformOptions(1));
    int faces = refiner->GetLevel(1).GetNumFaces();
    delete refiner;
    Osd::CpuVertexBuffer* buffer = Osd::CpuVertexBuffer::Create(3, 4);
    int vertices = buffer->GetNumVertices();
    delete buffer;
    return faces == 4 && vertices == 4 ? 0 : 1;
}
