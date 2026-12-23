/* Compresses a file in memory with zlib, checks that it comes back, and prints how small it got. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <zlib.h>

static unsigned char* read_file(const char* path, size_t* size) {
  FILE* file = fopen(path, "rb");
  if (file == NULL) return NULL;
  unsigned char* bytes = NULL;
  size_t capacity = 0;
  size_t got = 0;
  *size = 0;
  do {
    if (*size == capacity) {
      capacity = capacity == 0 ? 4096 : capacity * 2;
      unsigned char* larger = realloc(bytes, capacity);
      if (larger == NULL) break;
      bytes = larger;
    }
    got = fread(bytes + *size, 1, capacity - *size, file);
    *size += got;
  } while (got > 0);
  fclose(file);
  return bytes;
}

int main(int argc, char** argv) {
  if (argc != 2) {
    fprintf(stderr, "usage: plain-c <file>\n");
    return 64;
  }
  size_t size = 0;
  unsigned char* bytes = read_file(argv[1], &size);
  if (bytes == NULL) {
    fprintf(stderr, "cannot read %s\n", argv[1]);
    return 1;
  }

  uLongf packed_size = compressBound((uLong)size);
  uLongf back_size = (uLongf)size;
  unsigned char* packed = malloc(packed_size);
  unsigned char* back = malloc(size + 1);
  int ok = packed != NULL && back != NULL &&
           compress2(packed, &packed_size, bytes, (uLong)size, Z_BEST_COMPRESSION) == Z_OK &&
           uncompress(back, &back_size, packed, packed_size) == Z_OK && back_size == size &&
           memcmp(bytes, back, size) == 0;
  if (ok) {
    printf("zlib %s: %zu bytes became %lu, and came back the same\n", zlibVersion(), size, (unsigned long)packed_size);
  } else {
    fprintf(stderr, "zlib failed\n");
  }
  free(back);
  free(packed);
  free(bytes);
  return ok ? 0 : 1;
}
