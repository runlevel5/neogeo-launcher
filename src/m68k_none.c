/* No 68000 interpreter (build option NGL_NO_INTERPRETER, experimental - see docs/port/mslugx.md).
 *
 * Stands in for Musashi in a launcher that only runs lifted code (--port-only): it keeps the registers in
 * Musashi's own structure - the BIOS replacement and the save states read and write the CPU through that
 * interface, and a save state holds the structure as it is, so states of both builds load in both - and
 * does everything of the interface except executing an instruction. m68k_execute counts the instructions it
 * was asked for and says so; the count is printed at the end (0 for a game the lifted code covers). */
#include "m68kcpu.h"
#include "port.h"
#include <string.h>
#include <stdio.h>

m68ki_cpu_core m68ki_cpu;
static int reset_cycles;
int ngl_mus_in_insn;

void m68k_init(void) {}
void m68k_set_cpu_type(unsigned int type) { (void)type; CPU_SR_MASK = 0xA71F; CPU_ADDRESS_MASK = 0x00FFFFFF; }
unsigned int m68k_context_size(void) { return sizeof m68ki_cpu; }
unsigned int m68k_get_context(void *dst) { memcpy(dst, &m68ki_cpu, sizeof m68ki_cpu); return sizeof m68ki_cpu; }
void m68k_set_context(void *src) { memcpy(&m68ki_cpu, src, sizeof m68ki_cpu); }

unsigned int m68k_get_reg(void *context, m68k_register_t reg)
{
    m68ki_cpu_core *cpu = context ? (m68ki_cpu_core *)context : &m68ki_cpu;
    if (reg >= M68K_REG_D0 && reg <= M68K_REG_A7) return cpu->dar[reg - M68K_REG_D0];
    switch (reg) {
    case M68K_REG_PC:  return cpu->pc;
    case M68K_REG_PPC: return cpu->ppc;
    case M68K_REG_SP:  return cpu->dar[15];
    case M68K_REG_USP: return cpu->s_flag ? cpu->sp[0] : cpu->dar[15];
    case M68K_REG_ISP: return cpu->s_flag && !cpu->m_flag ? cpu->dar[15] : cpu->sp[4];
    case M68K_REG_SR:  return cpu->t1_flag | cpu->t0_flag | (cpu->s_flag << 11) | (cpu->m_flag << 11) | cpu->int_mask |
                              ((cpu->x_flag & XFLAG_SET) >> 4) | ((cpu->n_flag & NFLAG_SET) >> 4) | ((!cpu->not_z_flag) << 2) |
                              ((cpu->v_flag & VFLAG_SET) >> 6) | ((cpu->c_flag & CFLAG_SET) >> 8);
    default: return 0;
    }
}

void m68k_set_reg(m68k_register_t reg, unsigned int value)
{
    if (reg >= M68K_REG_D0 && reg <= M68K_REG_A7) { REG_DA[reg - M68K_REG_D0] = value; return; }
    switch (reg) {
    case M68K_REG_PC:  REG_PC = value; return;
    case M68K_REG_PPC: REG_PPC = value; return;
    case M68K_REG_SP:  REG_SP = value; return;
    case M68K_REG_USP: if (FLAG_S) REG_USP = value; else REG_SP = value; return;
    case M68K_REG_ISP: if (FLAG_S && !FLAG_M) REG_SP = value; else REG_ISP = value; return;
    case M68K_REG_SR:                             /* as Musashi: the flags, without changing the stack pointer */
        value &= CPU_SR_MASK;
        FLAG_T1 = BIT_F(value); FLAG_T0 = BIT_E(value);
        FLAG_INT_MASK = value & 0x0700;
        FLAG_X = BIT_4(value) << 4; FLAG_N = BIT_3(value) << 4; FLAG_Z = !BIT_2(value);
        FLAG_V = BIT_1(value) << 6; FLAG_C = BIT_0(value) << 8;
        FLAG_S = (value >> 11) & SFLAG_SET; FLAG_M = (value >> 11) & MFLAG_SET;
        return;
    default: return;
    }
}

void m68k_pulse_reset(void)
{
    CPU_STOPPED = 0;
    FLAG_T1 = FLAG_T0 = 0;
    FLAG_INT_MASK = 0x0700;
    CPU_INT_LEVEL = 0;
    REG_VBR = 0;
    REG_SP_BASE[FLAG_S | ((FLAG_S >> 1) & FLAG_M)] = REG_SP;
    FLAG_S = SFLAG_SET; FLAG_M = 0;
    REG_SP = m68k_read_memory_32(0);
    REG_PC = m68k_read_memory_32(4);
    reset_cycles = 40;                            /* what the 68000 takes for its reset; the first m68k_execute returns it */
}

int m68k_execute(int num_cycles)
{
    if (reset_cycles) { int rc = reset_cycles; reset_cycles = 0; return rc; }
    static int said;
    if (!said++) fprintf(stderr, "no 68000 interpreter in this build: code at %06x has no lifted routine (--port-only <lift.so>)\n", REG_PC & 0xFFFFFF);
    ngl_interp_count++;
    return num_cycles > 0 ? num_cycles : 4;
}

void m68k_set_irq(unsigned int int_level) { CPU_INT_LEVEL = int_level << 8; }
int  m68k_cycles_run(void) { return 0; }
void m68k_end_timeslice(void) {}

/* the launcher's additions to Musashi (musashi_glue_ngl.c, and the bus wait states in m68kcpu.c) */
int  ngl_mus_stopped(void) { return CPU_STOPPED != 0; }
void ngl_mus_set_stopped(int s) { if (s) CPU_STOPPED |= STOP_LEVEL_STOP; else CPU_STOPPED &= ~STOP_LEVEL_STOP; }
int  ngl_musashi_insn_pos(void) { return 0; }
int  ngl_musashi_boundary_pos(void) { return 0; }
void ngl_musashi_use_cycles(int c) { (void)c; }
unsigned char ngl_wz[16];                         /* bus wait states per address region (the translated code's time) */
void ngl_wait_set(const unsigned char wz[16]) { memcpy(ngl_wz, wz, 16); }
