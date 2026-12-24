math(EXPR QUILL_RAN "${QUILL_RAN}+1")
if(NOT TARGET Quill::quill)
  add_library(Quill::quill INTERFACE IMPORTED)
endif()
