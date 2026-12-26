/*
 * Copyright (C) 2024,2005 Soar Qin<soarchin@gmail.com>

 * Use of this source code is governed by an MIT-style
 * license that can be found in the LICENSE file or at
 * https://opensource.org/licenses/MIT.
 */

#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

extern void *get_module_image_base(const wchar_t *module_name, size_t *size);

typedef struct {
    uint8_t *base;
    size_t size;
} image_section_t;

image_section_t get_image_section(uint8_t *base, size_t size, const char *name);
uint8_t *image_scan_unique(image_section_t section, const char *pattern);
/* The signature must cover all four bytes at operand. */
void *image_rel32(const uint8_t *operand, image_section_t target, size_t length);

#ifdef __cplusplus
}
#endif
