#include <oatpp/core/Types.hpp>
#include <oatpp/core/base/Environment.hpp>
#include <oatpp/parser/json/mapping/ObjectMapper.hpp>

int main() {
    oatpp::base::Environment::init();
    bool ok;
    {
      auto mapper = oatpp::parser::json::mapping::ObjectMapper::createShared();
      oatpp::Vector<oatpp::Int32> list({1, 2, 3});
      ok = mapper->writeToString(list) == "[1,2,3]";
    }
    oatpp::base::Environment::destroy();
    return ok ? 0 : 1;
}
