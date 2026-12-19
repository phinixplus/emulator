#ifndef PPLUSEMU_CORE_CPU_H
#define PPLUSEMU_CORE_CPU_H

#include <stdint.h>

#include "io.h"
#include "mem.h"

typedef struct ipm ipm_t;
typedef struct cpu {
	struct {
		uint64_t step_count;
	} diag;

	struct {
		uint32_t ip;
		uint32_t gpr[16];
		uint8_t cond;
	} arch;

	mem_t mem;
	io_t io;
	ipm_t *ipm;
} cpu_t;

void cpu_new(cpu_t *cpu, mem_t memory, io_t io);
void cpu_del(cpu_t *cpu);

void cpu_execute(cpu_t *cpu);

#endif // PPLUSEMU_CORE_CPU_H
