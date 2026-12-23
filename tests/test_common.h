#ifndef TEST_COMMON_H
#define TEST_COMMON_H

#include <stdio.h>

#define CHECK(expression)                                                    \
    do {                                                                     \
        if (!(expression)) {                                                 \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #expression); \
            return 0;                                                        \
        }                                                                    \
    } while (0)

/* Each test returns 1 when it passes and 0 when a CHECK fails. */
int test_ines_loader(void);
int test_nrom(void);

#endif
