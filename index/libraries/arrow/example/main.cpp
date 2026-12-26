#include <arrow/api.h>

int main() {
    arrow::Int64Builder builder;
    if (!builder.Append(42).ok()) return 1;
    auto res = builder.Finish();
    return (res.ok() && (*res)->length() == 1) ? 0 : 1;
}
