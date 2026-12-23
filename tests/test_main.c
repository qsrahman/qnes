#include <stdio.h>
#include <string.h>

#include <m6502.h>
#include <qnes.h>

#define CHECK(expression)                                                    \
    do {                                                                     \
        if (!(expression)) {                                                 \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #expression); \
            return 0;                                                        \
        }                                                                    \
    } while (0)

static int test_the_library_reports_the_project_version(void) {
    CHECK(strcmp(qnes_version(), "0.1.0") == 0);
    return 1;
}

/* The CPU library is linked through qnes_core: NOP is opcode $EA and takes two cycles. */
static int test_the_cpu_library_is_linked(void) {
    const m6502_opcode_info_t* nop = m6502_get_opcode_info(0xEA);

    CHECK(nop != NULL);
    CHECK(nop->min_cycles == 2);
    return 1;
}

int main(void) {
    if (!test_the_library_reports_the_project_version() || !test_the_cpu_library_is_linked()) {
        return 1;
    }
    return 0;
}
