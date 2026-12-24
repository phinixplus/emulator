#include "cpu.h"

#include <assert.h>
#include <limits.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <pthread.h>

#include "ipm.h"

typedef struct cpu_object {
	pthread_t thread;
	pthread_mutex_t mutex;
	pthread_cond_t cond;
	atomic_uintmax_t total_cycles;
	uint64_t cycle_budget;
	atomic_bool is_running;

	struct {
		uint32_t ip;
		uint32_t gpr[16];
		uint8_t cond;
	} arch;

	mem_t mem;
	io_t io;
} cpu_object_t;

typedef union instruction {
	uint32_t instr_word;
	struct {
		uint8_t opcode;
		uint8_t gaddr_block;
		uint8_t funct_block;
		uint8_t caddr_block;
	};
} instruction_t;
static_assert(sizeof (instruction_t) == 4);

typedef struct opcode {
	enum opcode_type {
		INVALID = 0,
		WGGIH,  WCGIH,
		WCGGIB, WCC3G
	} type;
	union {
		enum opcode_wcgih {
			CJL, JMP
		} wcgih;
		enum opcode_wggih {
			JNL,  BEQ,  BNE,  AUI,  REL,
			ADDi, MULi, ANDi, NIMi, IORi, XORi,
			LWS,  LWU,  SW,   LHS,  LHU,  SH,
			LBS,  LBU,  SB,   INP,  OUT
		} wggih;
		enum opcode_wcggib {
			_SLi, _SRi
		} wcggib;
		enum opcode_wcc3g {
			_ASr, _BWr, _SLr, _SRr, _MLr, _CCM
		} wcc3g;
	};
} opcode_t;

#define WCGIH( ADDR, TYPE) [ADDR] = {.type = WCGIH,  .wcgih  = TYPE}
#define WGGIH( ADDR, TYPE) [ADDR] = {.type = WGGIH,  .wggih  = TYPE}
#define WCGGIB(ADDR, TYPE) [ADDR] = {.type = WCGGIB, .wcggib = TYPE}
#define WCC3G( ADDR, TYPE) [ADDR] = {.type = WCC3G,  .wcc3g  = TYPE}
static const opcode_t opcodes[256] = {
	WCGIH(0x10, CJL),   WCGIH(0x11, JMP),   WGGIH(0x12, JNL),
	WGGIH(0x14, BEQ),   WGGIH(0x15, BNE),   WGGIH(0x16, AUI),   WGGIH(0x17, REL),
	WGGIH(0x18, ADDi),  WGGIH(0x19, MULi),
	WGGIH(0x1C, ANDi),  WGGIH(0x1D, NIMi),  WGGIH(0x1E, IORi),  WGGIH(0x1F, XORi),

	WGGIH(0x20, LBS),   WGGIH(0x21, LBU),   WGGIH(0x22, LHS),   WGGIH(0x23, LHU),
	WGGIH(0x24, LWS),   WGGIH(0x25, LWU),
	WGGIH(0x28, SB),    WGGIH(0x29, SH),    WGGIH(0x2A, SW),
	WGGIH(0x2C, INP),   WGGIH(0x2D, OUT),

	WCGGIB(0x30, _SLi), WCGGIB(0x31, _SRi), WCC3G(0x32, _SLr),  WCC3G(0x33, _SRr),
	WCC3G(0x34, _CCM),  WCC3G(0x38, _ASr),  WCC3G(0x39, _MLr),  WCC3G(0x3C, _BWr),
};

// static inline bool check_overflow(uint32_t x, uint32_t y) {
// 	bool neg_x = EXTRACT(x, 1, 31), neg_y = EXTRACT(y, 1, 31);
// 	return neg_x == neg_y && EXTRACT(x + y, 1, 31) != neg_x;
// }

// static inline bool check_carry(uint32_t x, uint32_t y) {
// 	return y > UINT32_MAX - x;
// }

// static inline bool check_karry(uint32_t x, uint32_t y) {
// 	return check_overflow(x, y) != EXTRACT(x + y, 1, 31);
// }

typedef enum write_mask {
	WRITE_NONE = 0,
	WRITE_GPR  = 1 << 0,
	WRITE_CCR  = 1 << 1,
	WRITE_IP   = 1 << 2
} write_mask_t;

static write_mask_t execute_wcgih(
	cpu_t cpu, enum opcode_wcgih type,
	uint16_t imm, uint32_t *tgt_g, bool *tgt_c
) {
	switch(type) {
		case CJL:
			if(!*tgt_c) return WRITE_NONE;
			*tgt_g = cpu->arch.ip + 4;
			cpu->arch.ip += (((uint32_t) (int16_t) imm) << 1);
			return WRITE_GPR | WRITE_IP;
		case JMP:
			if(!*tgt_c) return WRITE_NONE;
			cpu->arch.ip = (((uint32_t) (int16_t) imm) << 1) + *tgt_g;
			return WRITE_IP;
	}
	return WRITE_NONE;
}

static write_mask_t execute_wggih(
	cpu_t cpu, enum opcode_wggih type,
	uint16_t imm, uint32_t *tgt_g, uint32_t src_g
) {
	return WRITE_NONE;
}

static write_mask_t execute_wcggib(
	cpu_t cpu, enum opcode_wcggib type, uint8_t funct,
	uint8_t imm, uint32_t *tgt_g, uint32_t src_g, bool *tgt_c
) {
	return WRITE_NONE;
}

static write_mask_t execute_wcc3g(
	cpu_t cpu, enum opcode_wcc3g type, uint8_t funct,
	uint32_t *tgt_g, uint32_t src_g1, uint32_t src_g2,
	bool *tgt_c, bool src_c, bool neg_tc
) {
	return WRITE_NONE;
}

static bool single_step(cpu_t cpu) {
	uint32_t inst_word = mem_fetch_word(cpu->mem, cpu->arch.ip);
	instruction_t instr = {inst_word};

	bool tgt_c, src_c;
	uint32_t tgt_g  = cpu->arch.gpr[instr.gaddr_block & 15];
	uint32_t src_g1 = cpu->arch.gpr[instr.gaddr_block >> 4];
	uint32_t src_g2 = cpu->arch.gpr[instr.funct_block >> 4];
	uint16_t imm  = instr.funct_block << 8 | instr.caddr_block;

	write_mask_t results = WRITE_NONE;
	opcode_t opcode = opcodes[instr.opcode];
	switch(opcode.type) {
		#define GET_COND(I) (EXTRACT(cpu->arch.cond, 1, (I) & 7 ) != 0)
		#define SET_COND(I, B) cpu->arch.cond = (cpu->arch.cond & \
			~MASK(1, I)) | ((B) ? 1u : 0) << ((I) & 7)
		case WCGIH:
			tgt_c = GET_COND(instr.gaddr_block >> 4);
			if(instr.gaddr_block & 0x80) tgt_c = !tgt_c;
			results = execute_wcgih(cpu, opcode.wcgih, imm, &tgt_g, &tgt_c);
			SET_COND(instr.gaddr_block >> 4, tgt_c);
			break;
		case WGGIH:
			results = execute_wggih(cpu, opcode.wggih, imm, &tgt_g, src_g1);
			break;
		case WCGGIB:
			tgt_c = GET_COND(instr.gaddr_block >> 4);
			if(instr.gaddr_block & 0x80) tgt_c = !tgt_c;
			results = execute_wcggib(cpu, opcode.wcggib,
				instr.funct_block & 15, imm, &tgt_g, src_g2, &tgt_c);
			SET_COND(instr.gaddr_block >> 4, tgt_c);
			break;
		case WCC3G:
			tgt_c = GET_COND(instr.caddr_block >> 4);
			if(instr.caddr_block & 0x80) tgt_c  = !tgt_c;
			src_c = GET_COND(instr.caddr_block);
			if(instr.caddr_block & 0x08) src_c  = !src_c;
			results = execute_wcc3g(cpu, opcode.wcc3g, instr.funct_block & 15,
				&tgt_g, src_g1, src_g2, &tgt_c, src_c, instr.caddr_block & 0x80);
			break;
		case INVALID:
			atomic_store(&cpu->is_running, true);
			fprintf(stderr,
				"Execution of undefined opcode: %02xh at %08xh\n",
				instr.opcode, cpu->arch.ip
			);
			return false;
	}

	if(results & WRITE_GPR) cpu->arch.gpr[instr.gaddr_block & 15] = tgt_g;
	if(results & WRITE_CCR) SET_COND(instr.caddr_block >> 4, tgt_c);
	if(!(results & WRITE_IP)) cpu->arch.ip += 4;
	SET_COND(0, 0);
	return true;
}

static void *cpu_thread(void *args) {
	cpu_t cpu = args;
	atomic_store(&cpu->is_running, true);
	while(atomic_load(&cpu->is_running)) {
		pthread_mutex_lock(&cpu->mutex);
		uint64_t cycles = cpu->cycle_budget;
		if(cycles != 0) cpu->cycle_budget = 0;
		else pthread_cond_wait(&cpu->cond, &cpu->mutex);
		pthread_mutex_unlock(&cpu->mutex);

		for(uint64_t i = 0; i < cycles && atomic_load(&cpu->is_running); i++)
			single_step(cpu) && atomic_fetch_add(&cpu->total_cycles, 1);
	}
	pthread_exit(NULL);
}

cpu_t cpu_new(mem_t mem, io_t io) {
	cpu_t cpu = calloc(1, sizeof (cpu_object_t));
	cpu->arch.cond = 0xFE;
	cpu->mem = mem, cpu->io = io;

	pthread_mutex_init(&cpu->mutex, NULL);
	pthread_cond_init(&cpu->cond, NULL);
	pthread_create(&cpu->thread, NULL, cpu_thread, cpu);
	
	return cpu;
}

void cpu_del(cpu_t cpu) {
	atomic_store(&cpu->is_running, false);
	pthread_mutex_lock(&cpu->mutex);
	pthread_cond_signal(&cpu->cond);
	pthread_mutex_unlock(&cpu->mutex);

	pthread_join(cpu->thread, NULL);
	pthread_cond_destroy(&cpu->cond);
	pthread_mutex_destroy(&cpu->mutex);
	io_del(cpu->io);
	mem_del(cpu->mem);
}

void cpu_advance(cpu_t cpu, uint64_t steps) {
	pthread_mutex_lock(&cpu->mutex);
	cpu->cycle_budget += steps;
	pthread_cond_signal(&cpu->cond);
	pthread_mutex_unlock(&cpu->mutex);
}

uintmax_t cpu_get_cycles(cpu_t cpu) {
	return atomic_load(&cpu->total_cycles);
}
