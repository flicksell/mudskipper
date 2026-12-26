#include <boost/version.hpp>
#include <boost/regex.hpp>

int main() {
    boost::regex rx("h.llo");
    return BOOST_VERSION > 0 && boost::regex_match("hello", rx) ? 0 : 1;
}
