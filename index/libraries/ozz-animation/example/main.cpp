#include <ozz/animation/offline/raw_skeleton.h>
#include <ozz/animation/offline/skeleton_builder.h>
#include <ozz/animation/runtime/skeleton.h>

int main() {
    ozz::animation::offline::RawSkeleton raw;
    raw.roots.resize(1);
    raw.roots[0].name = "root";
    auto skeleton = ozz::animation::offline::SkeletonBuilder()(raw);
    return skeleton && skeleton->num_joints() == 1 ? 0 : 1;
}
