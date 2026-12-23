#ifndef TEST_COMMON_H
#define TEST_COMMON_H

#include <cstdio>

#define CHECK(expression)                                                         \
    do {                                                                          \
        if (!(expression)) {                                                      \
            std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #expression); \
            return false;                                                         \
        }                                                                         \
    } while (0)

/* Each test returns true when it passes and false when a CHECK fails. */
bool test_cpu();
bool test_cpu_bus();
bool test_ines_loader();
bool test_nrom();

#endif
