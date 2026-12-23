# Repository Instructions

## Authority and workflow

- `PLAN.md` holds the steps and their gates; the nesdev wiki (https://www.nesdev.org/wiki/) and the
  test ROMs' own documentation are the references for hardware behavior.
- Do one pending plan step per turn, then stop for user review. Before a step, state its goal,
  expected files and test gate. Do not mark a step done without its gate.
- Where a step lists numbered sub-steps, each is one review turn.
- Do not guess hardware behavior. Find the evidence (wiki page, test ROM, another emulator's
  documented behavior), record it in the code comment or the plan step, and choose one behavior.
  Never invent timing.
- Add files or dependencies only for a concrete need. Keep default builds offline.

## Project constraints

- The core, its tests and the frontend are C++17 with CMake/CTest and no compiler extensions. The
  CPU is the C library `../mos65xx`, used through its public header `m6502.h` only (it has
  `extern "C"` guards). The interactive frontend uses wxWidgets in its own optional target
  (`frontend/`); nothing in the core includes wxWidgets headers. Never modify `../mos65xx` from here: a CPU bug or missing feature is reported to the
  user, who decides where it is fixed.
- Style: everything lives in `namespace qnes`; types are `PascalCase`, functions, variables and
  enumerators `snake_case`, data members end in `_`; `enum class` for enumerations. Use the standard
  library (`std::vector`, `std::array`, `std::optional`, `std::unique_ptr`) before writing a helper,
  and `constexpr` before `#define`. Components with variants (mappers) are classes with a virtual
  interface. No exceptions are thrown by the core: errors are return values (`enum class` codes,
  `std::optional`, or a null `std::unique_ptr`); allocation failure is the one thing not handled.
  No RTTI. Do not use C++20 features (`std::span`, designated initializers, concepts).
- Configure the CPU as a Ricoh 2A03: NMOS 6502 with `decimal_disabled` set.
- The emulation core (CPU glue, bus, PPU, APU, cartridge, mappers, input) is portable C++ with no
  window, audio, file-system or OS API. The caller gives it ROM bytes, controller state, a frame
  buffer and an audio sample buffer. Frontends (wxWidgets, image dumps, test runners) live outside the
  core and depend on it, never the reverse.
- One cycle is the unit of time: a CPU cycle ticks the CPU once, then the PPU three times (NTSC) and
  the APU once. Do not run a component ahead for a whole instruction or a whole frame; reads and
  writes of registers must see state as of their own cycle.
- Timing-sensitive state (vblank flag, NMI edge, IRQ level, DMA stalls) is wired through the CPU's
  line setters and RDY, not through special cases around `m6502_tick`.

## Engineering and validation

- Each component gets a focused test before or with its implementation. Where hardware behavior is
  the point, test the cycle, not only the end state.
- Test ROMs and other external data are never vendored or committed. Tests that need them take a
  CMake cache path (`QNES_*_DIR`, or `QNES_*_ROM`/`QNES_*_LOG` for single files) and are skipped when it
  is empty. Downloading anything needs the
  user's permission first: name the file, source and size.
- Review licensing before copying code or data from another emulator or from a ROM.
- Run focused tests for each step and the full suite at phase gates; run sanitizers where available.
  Do not claim a check passed unless it ran and its result was verified.
- Game ROMs are the user's own; the repository contains none and never will.

## Documentation and reporting

- `README.md` covers build, run and the entry points. Add `ONBOARDING.md` (a walk through the code
  as it exists, updated in the same change that adds, changes or removes a function, type, file or
  test) once there is code to walk through. Do not restate `PLAN.md` in either, and add no other
  guide.
- At each step report what changed, files, validation, known limitations and the next pending step.
