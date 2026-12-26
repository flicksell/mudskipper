#include <grpcpp/grpcpp.h>

int main() {
    auto channel = grpc::CreateChannel("localhost:1", grpc::InsecureChannelCredentials());
    return channel != nullptr && !grpc::Version().empty() ? 0 : 1;
}
