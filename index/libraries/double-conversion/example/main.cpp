#include <string>
#include <double-conversion/double-conversion.h>

int main() {
    char buffer[32];
    double_conversion::StringBuilder builder(buffer, sizeof(buffer));
    double_conversion::DoubleToStringConverter::EcmaScriptConverter().ToShortest(0.1, &builder);
    return std::string(builder.Finalize()) == "0.1" ? 0 : 1;
}
