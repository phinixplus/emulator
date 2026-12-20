#ifndef PPLUSEMU_CORE_CPU_H
#define PPLUSEMU_CORE_CPU_H

#include <stdint.h>

#include "io.h"
#include "mem.h"

typedef struct cpu_object *cpu_t;

cpu_t cpu_new(mem_t mem, io_t io);
void cpu_del(cpu_t cpu);
void cpu_advance(cpu_t cpu, uint64_t steps);
uintmax_t cpu_get_cycles(cpu_t cpu);

#endif // PPLUSEMU_CORE_CPU_H
