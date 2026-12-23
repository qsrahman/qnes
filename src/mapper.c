#include <mapper.h>

bool mapper_cpu_read(mapper_t* mapper, uint16_t address, uint8_t* value) {
    return mapper->ops->cpu_read(mapper, address, value);
}

void mapper_cpu_write(mapper_t* mapper, uint16_t address, uint8_t value) {
    mapper->ops->cpu_write(mapper, address, value);
}

uint8_t mapper_ppu_read(mapper_t* mapper, uint16_t address) {
    return mapper->ops->ppu_read(mapper, address);
}

void mapper_ppu_write(mapper_t* mapper, uint16_t address, uint8_t value) {
    mapper->ops->ppu_write(mapper, address, value);
}

mirroring_t mapper_mirroring(const mapper_t* mapper) {
    return mapper->ops->mirroring(mapper);
}
