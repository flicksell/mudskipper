#include <cstdio>
#include <expat.h>
#include <zlib.h>

int main() {
  XML_Parser parser = XML_ParserCreate(nullptr);
  const bool read = XML_Parse(parser, "<a/>", 4, 1) == XML_STATUS_OK;
  XML_ParserFree(parser);
  std::printf("reader: zlib %s, expat %s\n", zlibVersion(), XML_ExpatVersion());
  return read ? 0 : 1;
}
