#include <qnes_mapper.h>

bool qnes_mapper_cpu_read(qnes_mapper_t* mapper, uint16_t address, uint8_t* value) {
    return mapper->ops->cpu_read(mapper, address, value);
}

void qnes_mapper_cpu_write(qnes_mapper_t* mapper, uint16_t address, uint8_t value) {
    mapper->ops->cpu_write(mapper, address, value);
}

uint8_t qnes_mapper_ppu_read(qnes_mapper_t* mapper, uint16_t address) {
    return mapper->ops->ppu_read(mapper, address);
}

void qnes_mapper_ppu_write(qnes_mapper_t* mapper, uint16_t address, uint8_t value) {
    mapper->ops->ppu_write(mapper, address, value);
}

qnes_mirroring_t qnes_mapper_mirroring(const qnes_mapper_t* mapper) {
    return mapper->ops->mirroring(mapper);
}
