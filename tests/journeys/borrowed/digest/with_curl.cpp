#include <curl/curl.h>

#include <cstdio>

int main() {
  curl_global_init(CURL_GLOBAL_DEFAULT);
  std::printf("curl %s\n", curl_version_info(CURLVERSION_NOW)->ssl_version);
  curl_global_cleanup();
}
