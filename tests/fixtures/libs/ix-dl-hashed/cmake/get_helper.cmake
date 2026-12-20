# As CPM's get_cpm.cmake: download into the build folder, checked against a hash, then include.
set(IX_HELPER_LOCATION "${CMAKE_BINARY_DIR}/cmake/helper.cmake")
file(DOWNLOAD "${IX_HELPER_URL}" "${IX_HELPER_LOCATION}"
     EXPECTED_HASH SHA256=${IX_HELPER_SHA256})
include("${IX_HELPER_LOCATION}")
