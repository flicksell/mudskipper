set(VORBIS_FROM_MODULE TRUE)
add_library(Ogg::ogg IMPORTED UNKNOWN)
add_library(Vorbis::vorbis IMPORTED UNKNOWN)
set(Vorbis_FOUND TRUE)
