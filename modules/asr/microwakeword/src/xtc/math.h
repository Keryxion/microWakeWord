#pragma once
#include_next <math.h>
// XTC 15.3 libc++ imports these C99 names from the global namespace,
// but its target math.h omits them.
typedef float float_t;
typedef double double_t;
