#ifndef QNES_IRQ_SOURCE_H
#define QNES_IRQ_SOURCE_H

namespace qnes {

/*
 * Something that can pull the CPU's IRQ line low: the APU's frame counter and DMC, a mapper's
 * counter (https://www.nesdev.org/wiki/IRQ). The line is open-collector, so it is asserted while
 * any source is; a source says only whether it is, and keeps asserting until the program
 * acknowledges it by whatever the device's register is.
 */
class IrqSource {
public:
    virtual ~IrqSource() = default;

    virtual bool irq_asserted() const = 0;
};

}  // namespace qnes

#endif
