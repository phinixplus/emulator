#include "cpu.h"

#include <assert.h>
#include <limits.h>
#include <stdbool.h>
#include <stdio.h>

#include "main.h"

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

void cpu_new(cpu_t *cpu, mem_t mem, io_t io) {
	cpu->diag.step_count = 0;

	cpu->arch.ip = 0;
	cpu->arch.cond &= ~1;
	for(unsigned i = 0; i<16; i++)
		cpu->arch.gpr[i] = 0;

	cpu->mem = mem, cpu->io = io;
}

void cpu_del(cpu_t *cpu) {
	io_del(cpu->io);
	mem_del(cpu->mem);
}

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

#define PUT_WCGIH( ADDR, TYPE) [ADDR] = {.type = WCGIH,  .wcgih  = TYPE}
#define PUT_WGGIH( ADDR, TYPE) [ADDR] = {.type = WGGIH,  .wggih  = TYPE}
#define PUT_WCGGIB(ADDR, TYPE) [ADDR] = {.type = WCGGIB, .wcggib = TYPE}
#define PUT_WCC3G( ADDR, TYPE) [ADDR] = {.type = WCC3G,  .wcc3g  = TYPE}
static const opcode_t opcodes[256] = {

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

static void execute_wcgih(
	cpu_t *cpu, enum opcode_wcgih type,
	uint16_t imm, uint32_t *tgt_g, bool *tgt_c
) {

}

static void execute_wggih(
	cpu_t *cpu, enum opcode_wggih type,
	uint16_t imm, uint32_t *tgt_g, uint32_t src_g
) {

}

static void execute_wcggib(
	cpu_t *cpu, enum opcode_wcggib type, uint8_t funct,
	uint8_t imm, uint32_t *tgt_g, uint32_t src_g, bool *tgt_c
) {

}

static void execute_wcc3g(
	cpu_t *cpu, enum opcode_wcc3g type, uint8_t funct,
	uint32_t *tgt_g, uint32_t src_g1, uint32_t src_g2,
	bool *tgt_c, bool src_c, bool neg_tc
) {

}

void cpu_execute(cpu_t *cpu) {
	uint32_t inst_word = mem_fetch_word(cpu->mem, cpu->arch.ip);
	instruction_t instr = {inst_word};

	uint32_t tgt_g  = cpu->arch.gpr[instr.gaddr_block & 15];
	uint32_t src_g1 = cpu->arch.gpr[instr.gaddr_block >> 4];
	uint32_t src_g2 = cpu->arch.gpr[instr.funct_block >> 4];
	uint16_t imm  = instr.funct_block << 8 | instr.caddr_block;

	opcode_t opcode = opcodes[instr.opcode];
	switch(opcode.type) {
		bool tgt_c, src_c;
		#define GET_COND(I) (EXTRACT(cpu->arch.cond, 1, (I) & 7 ) != 0)
		#define SET_COND(I, B) cpu->arch.cond = cpu->arch.cond & \
			~MASK(1, I) | ((B) ? 1 : 0) << ((I) & 7)
		case WCGIH:
			tgt_c = GET_COND(instr.gaddr_block >> 4);
			if(instr.gaddr_block & 0x80) tgt_c = !tgt_c;
			execute_wcgih(cpu, opcode.wcgih, imm, &tgt_g, &tgt_c);
			SET_COND(instr.gaddr_block >> 4, tgt_c);
			break;
		case WGGIH:
			execute_wggih(cpu, opcode.wggih, imm, &tgt_g, src_g1);
			break;
		case WCGGIB:
			tgt_c = GET_COND(instr.gaddr_block >> 4);
			if(instr.gaddr_block & 0x80) tgt_c = !tgt_c;
			execute_wcggib(cpu, opcode.wcggib, instr.funct_block & 15,
				imm, &tgt_g, src_g2, &tgt_c);
			SET_COND(instr.gaddr_block >> 4, tgt_c);
			break;
		case WCC3G:
			tgt_c = GET_COND(instr.caddr_block >> 4);
			if(instr.caddr_block & 0x80) tgt_c  = !tgt_c;
			src_c = GET_COND(instr.caddr_block);
			if(instr.caddr_block & 0x08) src_c  = !src_c;
			execute_wcc3g(cpu, opcode.wcc3g, instr.funct_block & 15, &tgt_g,
				src_g1, src_g2, &tgt_c, src_c, instr.caddr_block & 0x80);
			SET_COND(instr.caddr_block >> 4, tgt_c);
			break;
		case INVALID:
			stop_running();
			fprintf(stderr,
				"Execution of undefined opcode: %02xh at %08xh\n",
				instr.opcode, cpu->arch.ip
			);
			return;
	}

	cpu->arch.gpr[instr.gaddr_block & 15] = tgt_g;
	cpu->diag.step_count++;
}
