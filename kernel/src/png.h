#pragma once
#include <stdint.h>
#include "io.h"

struct png_ihdr {
    uint32_t width;
    uint32_t height;

    uint8_t bit_depth;
    uint8_t color_type;
    uint8_t compression;
    uint8_t filter;
    uint8_t interlace;
};

int png_check_signature(const uint8_t *data, uint32_t size);

int png_read_ihdr(
    const uint8_t *data,
    uint32_t size,
    struct png_ihdr *header
);


int png_inflate(
    const uint8_t *input,
    uint32_t input_size,
    uint8_t *output,
    uint32_t output_size
);

int png_find_idat(
    const uint8_t *data,
    uint32_t size,
    uint32_t *idat_offset,
    uint32_t *idat_size
);