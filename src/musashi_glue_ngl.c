/* access to Musashi's internal STOP state (for comparison with translated code). */
#include "m68kcpu.h"
int  ngl_mus_stopped(void) { return CPU_STOPPED != 0; }
void ngl_mus_set_stopped(int s) { if (s) CPU_STOPPED |= STOP_LEVEL_STOP; else CPU_STOPPED &= ~STOP_LEVEL_STOP; }

/* cycles of the running Musashi time slice up to the end of the current instruction (Musashi counts an
   instruction's cycles after its handler, the translated code before its body) */
int ngl_musashi_insn_pos(void) { return m68k_cycles_run() + CYC_INSTRUCTION[REG_IR]; }

/* instruction boundary where an interrupt is taken: at the start of m68k_execute, or after the instruction
   whose SR change let it in (its cycles are counted after the handler) */
extern int ngl_mus_in_insn;
int ngl_musashi_boundary_pos(void) { return m68k_cycles_run() + (ngl_mus_in_insn ? CYC_INSTRUCTION[REG_IR] : 0); }
void ngl_musashi_use_cycles(int c) { USE_CYCLES(c); }
