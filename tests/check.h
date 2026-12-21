// Minimal test helpers shared by the host unit tests.
#pragma once

#include <cstdio>

static int failures = 0;

#define CHECK(cond)                                                    \
    do                                                                 \
    {                                                                  \
        if(!(cond))                                                    \
        {                                                              \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                \
        }                                                              \
    } while(0)

/** Prints a summary and returns the process exit code. */
static inline int Report(const char *name)
{
    if(failures == 0)
        std::printf("All %s tests passed\n", name);
    return failures == 0 ? 0 : 1;
}
