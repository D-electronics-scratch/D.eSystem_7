#include "png.h"
#include "third_party/miniz-3.1.2/miniz.h"
static tinfl_decompressor png_inflator;

static void png_inflate_init(void) {
    tinfl_init(&png_inflator);
}

int png_check_signature(const uint8_t *data, uint32_t size) {
    static const uint8_t signature[8] = {
        0x89, 0x50, 0x4E, 0x47,
        0x0D, 0x0A, 0x1A, 0x0A
    };

    if (data == 0 || size < 8) {
        return 0;
    }

    for (uint32_t i = 0; i < 8; i++) {
        if (data[i] != signature[i]) {
            return 0;
        }
    }

    return 1;
}

static uint32_t read_be32(const uint8_t *data) {
    return ((uint32_t)data[0] << 24) |
           ((uint32_t)data[1] << 16) |
           ((uint32_t)data[2] << 8) |
           (uint32_t)data[3];
}

int png_read_ihdr(
    const uint8_t *data,
    uint32_t size,
    struct png_ihdr *header
) {
    if (data == 0 || header == 0 || size < 33) {
        return 0;
    }

    if (!png_check_signature(data, size)) {
        return 0;
    }

    if (read_be32(data + 8) != 13) {
        return 0;
    }

    if (data[12] != 'I' ||
        data[13] != 'H' ||
        data[14] != 'D' ||
        data[15] != 'R') {
        return 0;
    }

    header->width = read_be32(data + 16);
    header->height = read_be32(data + 20);

    header->bit_depth = data[24];
    header->color_type = data[25];
    header->compression = data[26];
    header->filter = data[27];
    header->interlace = data[28];

    if (header->width == 0 || header->height == 0) {
        return 0;
    }

    if (header->compression != 0 ||
        header->filter != 0 ||
        header->interlace > 1) {
        return 0;
    }

    return 1;
}




int png_find_idat(
    const uint8_t *data,
    uint32_t size,
    uint32_t *idat_offset,
    uint32_t *idat_size
) {
    if (data == 0 || idat_offset == 0 || idat_size == 0) {
        return 0;
    }

    if (!png_check_signature(data, size)) {
        return 0;
    }

    uint32_t offset = 8;

    while (offset <= size && size - offset >= 12) {
        uint32_t chunk_size = read_be32(data + offset);

        if (chunk_size > size - offset - 12) {
            return 0;
        }

        const uint8_t *type = data + offset + 4;

        if (type[0] == 'I' &&
            type[1] == 'D' &&
            type[2] == 'A' &&
            type[3] == 'T') {

            *idat_offset = offset + 8;
            *idat_size = chunk_size;

            return 1;
        }

        offset += chunk_size + 12;
    }

    return 0;
}