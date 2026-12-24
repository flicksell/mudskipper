# protobuf's own CMake function: runs protoc during the build and adds what it writes to the program.
protobuf_generate(
  TARGET bin_protobuf-messages
  PROTOS "${MUD_PROJECT_DIR}/proto/address_book.proto"
  IMPORT_DIRS "${MUD_PROJECT_DIR}/proto"
  PROTOC_OUT_DIR "${CMAKE_BINARY_DIR}/generated"
)
target_include_directories(bin_protobuf-messages PRIVATE "${CMAKE_BINARY_DIR}/generated")
