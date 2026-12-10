/* Source port scaffolding (experimental, per game): untimed mode, native routines that replace translated ones by
 * address, and a checker that compares each call of a native routine with the original code. See port.c. */
#ifndef NGL_PORT_H
#define NGL_PORT_H
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

/* A native routine: called by the dispatcher instead of the 68000 routine at addr, with the 68000 state in
 * ng_cpu (CPU.pc = addr, the return address on the stack). It works on ng_cpu and the bus (neogeorecomp/bus.h)
 * and leaves like the original: usually by popping the return address into CPU.pc. */
typedef struct {
    uint32_t addr;
    void (*fn)(void);
    const char *name;
    uint32_t ignore;        /* PORT_IGN_*: state the checker does not compare */
} PortRoutine;
#define PORT_IGN_D(n)   (1u << (n))          /* data register n */
#define PORT_IGN_A(n)   (1u << (8 + (n)))    /* address register n */
#define PORT_IGN_FLAGS  (1u << 16)           /* X N Z V C */
#define PORT_IGN_STACK  (1u << 17)           /* RAM below the stack pointer the routine returns with */

/* A game the port knows: identified by the set name and the hash of the first MiB of its P-ROM. */
typedef struct {
    const char *set;
    uint32_t prom_hash;
    const uint32_t *yield; int nyield;        /* instruction addresses of the loops that wait for the next frame */
    const PortRoutine *routines; int nroutines;
    uint32_t tick_addr; int tick_normal;      /* RAM byte with the vblanks of the last logic tick, its normal value */
    void (*frame_start)(void);                /* host renderer: before every emulated frame (may be NULL) */
    /* --port-probe: constructs an input for the routine at addr from the state of a real call (variant 0, 1,
       ...; changes registers and RAM) and returns the address of the routine to compare from it - usually addr,
       or a sibling that takes the same input. 0 = no such variant; the state must then be untouched.
       Variant -1 only asks whether the routine has variants and changes nothing. */
    uint32_t (*probe)(uint32_t addr, int variant);
} PortGame;

extern int ngl_untimed;      /* --untimed: the 68000 is not limited by its clock between two waits;
                                2 (--untimed-exact): the work phase stops at the first instruction of a wait
                                loop, not at the next sample, so the result does not depend on how the work
                                is run */
extern int ngl_port;         /* --port: native routines replace translated ones */
extern int ngl_port_check;   /* --port-check: every call of a native routine is compared with the original */

void port_init(const char *set, uint32_t prom_hash);
bool port_is_yield(uint32_t pc);
bool port_hooked(uint32_t pc);
bool port_dispatch(uint32_t pc);              /* dispatcher: true if a native routine ran */
void port_call(uint32_t addr, uint32_t ret);  /* native code: jsr addr (ret = the original return address) */
void port_tail(uint32_t addr);                /* native code: finish the routine in the original code from addr */
void port_stats(void);
/* Lifted code (tools/port_lift.py): the game's translated routines without the 68000's time, loaded from a
 * library of their own. They run in the untimed mode's work phase, in place of the translated code. */
extern int ngl_lift_budget;                   /* taken branches left before a lifted routine hands back */
extern int ngl_port_lifted;                   /* --port-lift: lifted code is loaded and used */
extern int ngl_port_only;                     /* --port-only: the lifted code is the game library; no translation */
extern unsigned long long ngl_interp_count;   /* instructions the 68000 interpreter has executed */
extern int ngl_free_exact;                    /* work phase in single steps: 1 translated code, 2 lifted code */
void port_lift_set(const char *path);         /* --port-lift FILE, before port_init */
bool port_lift_one(uint32_t pc);              /* one lifted routine from pc, if there is one */
bool port_lift_try(void);                     /* dispatcher: true if lifted code ran from CPU.pc */
/* marks a path of a native routine that no test run has reached, so no call has been checked there: says so
   once when it is reached (a --port-check run then checks it like any other call) */
#define PORT_UNTESTED(what) do { static bool seen_; if (ngl_port_probing) port_probe_mark(what); \
                                 else if (!seen_) { seen_ = true; port_untested(what); } } while (0)
/* the same for a path that no test run has reached, but that --port-probe has compared with the original from
   constructed inputs */
#define PORT_PROBED(what) do { static bool seen_; if (ngl_port_probing) port_probe_mark(what); \
                               else if (!seen_) { seen_ = true; port_probed(what); } } while (0)
void port_untested(const char *what);
void port_probed(const char *what);
void port_probe_mark(const char *what);
extern int ngl_port_probe;    /* --port-probe: the game runs the original code; at every call of a routine that
                                 has a native version, the game's constructed inputs are tried on both */
extern int ngl_port_probing;  /* a constructed input is running */
uint32_t port_rnd(void);      /* for the constructed inputs: the same sequence in every run */
int  port_tick_vblanks(int *normal);         /* vblanks the last logic tick took; 0 = not known for this game */

/* recomp_rt.c */
void recomp_run_free(int cyc);
void *recomp_fn_at(uint32_t pc);
/* asked before every dispatch of the timed run: 0 = go on, 1 = it ran a work phase, 2 = the program sleeps
   (the rest of the time slice passes without an instruction) */
extern int (*recomp_work_hook)(void);
extern int ngl_lift_pass;                     /* the next wait loop instruction is carried out, not handed back */
int  recomp_run_free_step(void);
bool recomp_cpu_stopped(void);
bool recomp_run_until_return(bool hooks);
void recomp_io_reset(void);
bool recomp_io_touched(void);
int recomp_io_writes(const void **log, size_t *bytes);
extern int ngl_port_bank_through;            /* verifying: writes to the cartridge's bank register are carried out */
uint32_t recomp_peek32(uint32_t a);

/* port_render.c: host renderer for a game's objects */
extern int ngl_port_render;        /* --port-render: the host draws the objects of the game's draw list */
extern int ngl_port_render_limit;  /* --port-render-limit: with the video chip's limit of 96 sprites per line */
void pr_begin(void);
void pr_column(int spr, uint16_t x_word, uint16_t scb3, uint16_t attr, const uint16_t *tiles, int n, bool flip_v);
void pr_end(void);
void pr_frame_start(void);
void pr_stats(void);
void port_frame_start(void);       /* main.c: before every emulated frame */

extern const PortGame port_mslug3, port_mslugx;
#endif
