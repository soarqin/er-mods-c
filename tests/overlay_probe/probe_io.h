#pragma once
#include <stdint.h>
void trace_io(const char *event, uintptr_t a, uintptr_t b, uintptr_t c, uintptr_t d);
#define TRACE_IO(tag, a, b, c, d) trace_io(tag, (uintptr_t)(a), (uintptr_t)(b), (uintptr_t)(c), (uintptr_t)(d))
