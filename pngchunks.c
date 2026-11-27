// List the chunks which appear in a given PNG image

#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/mman.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <string.h>
#include <math.h>
#include <ctype.h>
#include "chunk_meanings.h"
#include "pngchunks.h"

static void usage(void);

const char pngchunks_magic[8] = { 137, 'P', 'N', 'G', '\r', '\n', 26, '\n' };

// PNG chunk wire format: a four byte big-endian payload length, a four
// byte type code, the payload itself, then a four byte CRC. The IHDR
// payload is thirteen bytes, so every chunk after the first one starts
// on an offset that is not a multiple of four. Fields are therefore
// read a byte at a time -- casting the mapped file to a struct pointer
// would be an unaligned access, which is undefined behaviour and traps
// on architectures that do not permit it.
#define PNGCHUNKS_HEADER_LEN 8
#define PNGCHUNKS_TYPE_LEN 4
#define PNGCHUNKS_CRC_LEN 4
#define PNGCHUNKS_IHDR_LEN 13

static uint32_t
pngchunks_read_be32(const unsigned char *p)
{
  return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

int
pngchunks_walk(const unsigned char *data, size_t size, int verbose)
{
  const unsigned char *offset = data;
  size_t remaining = size;
  int lastchunk;

  // Check that the file is a PNG file
  if (remaining < sizeof(pngchunks_magic)
      || memcmp(pngchunks_magic, offset, sizeof(pngchunks_magic)) != 0)
    {
      if (verbose)
        fprintf(stderr, "This is not a PNG file...\n");
      return -1;
    }
  offset += sizeof(pngchunks_magic);
  remaining -= sizeof(pngchunks_magic);

  // Go into a loop reading chunks from memory until we hit the end chunk
  lastchunk = 0;
  while (!lastchunk)
    {
      if (remaining < PNGCHUNKS_HEADER_LEN)
        {
          if (verbose)
            fprintf(stderr, "Truncated chunk header\n");
          return -1;
        }

      uint32_t chunk_len = pngchunks_read_be32(offset);
      char type[PNGCHUNKS_TYPE_LEN];
      int32_t type_word;
      memcpy(type, offset + 4, sizeof(type));
      memcpy(&type_word, offset + 4, sizeof(type_word));

      if (verbose)
        printf("Chunk: Data Length %u (max %u), Type %d [%c%c%c%c]\n", chunk_len,
               (unsigned int)pow(2, 31) - 1, type_word, type[0], type[1], type[2], type[3]);
      offset += PNGCHUNKS_HEADER_LEN;
      remaining -= PNGCHUNKS_HEADER_LEN;

      // The chunk type bytes are attacker controlled, and isupper() is only
      // defined for values representable as unsigned char or EOF. A type byte
      // with the top bit set is a negative char, so cast before classifying.
      if (verbose)
        printf("  %s, %s, %s, %s\n",
               isupper((unsigned char)type[0]) ? chunk_meanings[0][0] : chunk_meanings[0][1],
               isupper((unsigned char)type[1]) ? chunk_meanings[1][0] : chunk_meanings[1][1],
               isupper((unsigned char)type[2]) ? chunk_meanings[2][0] : chunk_meanings[2][1],
               isupper((unsigned char)type[3]) ? chunk_meanings[3][0] : chunk_meanings[3][1]);

      if (memcmp(type, "IHDR", PNGCHUNKS_TYPE_LEN) == 0)
        {
          if (remaining < PNGCHUNKS_IHDR_LEN)
            {
              if (verbose)
                fprintf(stderr, "Truncated IHDR chunk\n");
              return -1;
            }
          if (verbose)
            {
              int32_t width = (int32_t)pngchunks_read_be32(offset);
              int32_t height = (int32_t)pngchunks_read_be32(offset + 4);
              unsigned char bitdepth = offset[8];
              unsigned char colortype = offset[9];
              unsigned char compression = offset[10];
              unsigned char filter = offset[11];
              unsigned char interlace = offset[12];

              printf("  IHDR Width: %d\n  IHDR Height: %d\n  IHDR Bitdepth: %d\n  IHDR Colortype: "
                     "%d\n  IHDR Compression: %d\n  IHDR Filter: %d\n  IHDR Interlace: %d\n",
                     width, height, bitdepth, colortype, compression, filter, interlace);

              if (compression == 0)
                printf("  IHDR Compression algorithm is Deflate\n");
              else
                printf("  IHDR Compression algorithm is unknown\n");

              if (filter == 0)
                printf("  IHDR Filter method is type zero (None, Sub, Up, Average, Paeth)\n");
              else
                printf("  IHDR Filter method is unknown\n");

              switch (interlace)
                {
                case 0:
                  printf("  IHDR Interlacing is disabled\n");
                  break;

                case 7:
                  printf("  IHDR Interlacing is Adam7\n");
                  break;

                default:
                  printf("  IHDR Interlacing method is unknown\n");
                  break;
                }
            }
        }
      else if (memcmp(type, "IDAT", PNGCHUNKS_TYPE_LEN) == 0)
        {
          if (verbose)
            printf("  IDAT contains image data\n");
        }
      else if (memcmp(type, "IEND", PNGCHUNKS_TYPE_LEN) == 0)
        {
          if (verbose)
            printf("  IEND contains no data\n");
          lastchunk = 1;
        }
      else
        {
          if (verbose)
            printf("  ... Unknown chunk type\n");
        }

      // Written as a subtraction so that a chunk_len of close to 2^32 cannot
      // overflow the comparison on platforms where size_t is 32 bits wide.
      if (remaining < PNGCHUNKS_CRC_LEN || chunk_len > remaining - PNGCHUNKS_CRC_LEN)
        {
          if (verbose)
            fprintf(stderr, "Chunk data extends beyond end of file\n");
          return -1;
        }
      offset += chunk_len;
      remaining -= chunk_len;
      if (verbose)
        printf("  Chunk CRC: %u\n", pngchunks_read_be32(offset));
      offset += PNGCHUNKS_CRC_LEN;
      remaining -= PNGCHUNKS_CRC_LEN;
    }

  return 0;
}

#ifndef PNGCHUNKS_NO_MAIN
int
main(int argc, char *argv[])
{
  unsigned char *data;
  int fd, rc;
  struct stat stat;

  if (argc != 2)
    usage();

  if ((fd = open(argv[1], O_RDONLY)) < 0)
    {
      fprintf(stderr, "Could not open the input PNG file\n");
      exit(1);
    }

  if (fstat(fd, &stat) < 0)
    {
      fprintf(stderr, "Could not determine file size\n");
      close(fd);
      exit(1);
    }

  if ((data = mmap(NULL, stat.st_size, PROT_READ, MAP_SHARED, fd, 0)) == MAP_FAILED)
    {
      fprintf(stderr, "Could not mmap data file\n");
      exit(1);
    }

  rc = pngchunks_walk(data, stat.st_size, 1);

  // Unmap the file
  if (munmap(data, stat.st_size) < 0)
    {
      fprintf(stderr, "Error unmapping memory\n");
      exit(1);
    }

  if (rc != 0)
    exit(1);
  return 0;
}

static void
usage(void)
{
  fprintf(stderr, "Usage: pngchunks <filename>\n");
  exit(1);
}
#endif
