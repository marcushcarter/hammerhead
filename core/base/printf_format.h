#pragma once
#ifdef _MSC_VER
#include <sal.h>
#define PRINTF_FORMAT _Printf_format_string_
#else
#define PRINTF_FORMAT
#endif
