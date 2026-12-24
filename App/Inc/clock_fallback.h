#ifndef CLOCK_FALLBACK_H
#define CLOCK_FALLBACK_H

#include <stdbool.h>

/* true, если кварц не запустился и МК работает от HSI (64 МГц). */
bool clock_hse_failed(void);

#endif
