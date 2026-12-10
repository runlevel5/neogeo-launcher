/* Source port scaffolding (experimental). Three pieces, all off unless asked for on the command line:
 *
 * --untimed     The 68000 keeps its clock only while the game waits. At the end of every picture line the CPU
 *               runs on, without time passing, until it reaches one of the game's wait loops (PortGame.yield).
 *               A logic tick therefore always finishes before the next frame: no slowdown. Video, sound and the
 *               interrupts keep their timing.
 * --port        Native routines (PortGame.routines) replace the translated 68000 routines at their addresses.
 *               Every call and return of translated code passes the dispatcher, which calls port_dispatch.
 * --port-check  Every call of a native routine is run twice from the same state: the native routine, then the
 *               original code. Registers, flags and work RAM are compared; the original's result is kept, so a
 *               wrong native routine cannot derail a check run. (It still differs slightly from a run without
 *               --port: a checked call is not interrupted, so interrupts can arrive a few instructions later.)
 *               Writes outside the RAM (video, sound, bank switch) are held back during both runs and compared
 *               as a sequence; the original then runs once more to carry them out. A call that cannot be
 *               compared (the original does not return, too many writes) is counted as unchecked.
 *
 * Native routines only run with a translated game (not in the interpreter). */
#include "port.h"
#include "platform.h"
#include "ngcd.h"
#include "recomp_rt.h"
#include <neogeorecomp/bus.h>
#include <string.h>
#include <stdlib.h>

int ngl_untimed, ngl_port, ngl_port_check;

static const PortGame *const games[] = { &port_mslug3, &port_mslugx };
static const PortGame *game;
static uint8_t *hook_idx;                 /* per word address below $100000: routine index + 1 */
static uint32_t env_yield[32]; static int n_env_yield;
typedef struct { uint64_t calls, checked, mismatch, unchecked; } Stat;
static Stat *stat;
static int depth;                         /* > 0: inside a check */
static bool in_reference;                 /* the original code is running for a check */

/* ---- lifted code ---- */
typedef void (*LiftFn)(void);
int ngl_lift_budget, ngl_free_exact, ngl_port_lifted;
int ngl_port_only; unsigned long long ngl_interp_count;
int ngl_lift_pass;                        /* the next wait loop instruction is carried out, not handed back */
#define LIFT_BUDGET 4000000
static const char *lift_path;
static LiftFn *lift_map;                  /* per word address below $100000 */
static const ngl_module_t *lift_mods; static int lift_nmods; static size_t lift_n;
static uint64_t lift_runs, lift_routines, lift_native, lift_dropped;
void port_lift_set(const char *path) { lift_path = path; }
/* Above the first MiB an address does not say which routine it is: the bank ROMs share the window at $200000,
   and the game copies code into its RAM. The translation knows what is there right now, so the lifted
   routine is found through the translated one (the two libraries have the same modules and tables). */
#define PAIR_SLOTS 0x20000
static struct { void *key; LiftFn fn; } *pair_map;
static inline uint32_t pair_hash(void *t) { return (uint32_t)((uintptr_t)t >> 2) * 2654435761u >> 15; }
static LiftFn lift_pair_fn(uint32_t pc)
{
    void *t = pair_map ? recomp_fn_at(pc) : NULL;
    if (!t) return NULL;
    for (uint32_t h = pair_hash(t); ; h++) {
        h &= PAIR_SLOTS - 1;
        if (!pair_map[h].key) return NULL;
        if (pair_map[h].key == t) return pair_map[h].fn;
    }
}
/* the lifted routine that holds pc, or NULL */
static inline LiftFn lift_fn(uint32_t pc)
{
    if (!lift_map || (pc & 1)) return NULL;
    if (pc < 0x100000) return lift_map[pc >> 1];
    if (pc < 0x300000) return lift_pair_fn(pc);
    return NULL;
}

static void lift_drop(LiftFn fn)          /* a routine the lifted mode must not run: all its addresses */
{
    for (uint32_t h = 0; pair_map && h < PAIR_SLOTS; h++) if (pair_map[h].fn == fn) pair_map[h].fn = NULL;
    const ngl_module_t *m = &lift_mods[0];
    for (size_t i = 0; i < *m->count; i++)
        if ((LiftFn)m->table[i].fn == fn && m->table[i].addr < 0x100000) lift_map[m->table[i].addr >> 1] = NULL;
}

static void lift_load(void)
{
    void *lib = plat_dlopen(lift_path);
    const ngl_module_t *lm = lib ? plat_dlsym(lib, "ngl_modules") : NULL;
    const int *ln = lib ? plat_dlsym(lib, "ngl_nmodules") : NULL;
    int tn = 0;
    const ngl_module_t *tm = recomp_module_list(&tn);
    if (!lm || !ln) { port_log("port: cannot load the lifted code %s\n", lift_path); return; }
    if (!tm || tn != *ln) { port_log("port: the lifted code %s was not made from this translation (%d modules, %d here)\n", lift_path, *ln, tn); return; }
    for (int i = 0; i < tn; i++)
        if (*tm[i].count != *lm[i].count || tm[i].base != lm[i].base || tm[i].hash != lm[i].hash) {
            port_log("port: the lifted code %s was not made from this translation (module %d)\n", lift_path, i);
            return;
        }
    const int *direct = plat_dlsym(lib, "ngl_lift_direct"), *nh = plat_dlsym(lib, "ngl_lift_nhooks");
    const uint32_t *hk = plat_dlsym(lib, "ngl_lift_hooks");
    if (direct && *direct && nh && hk)            /* its C calls go past the dispatcher: only right for the routines it knew */
        for (int i = 0; game && i < game->nroutines; i++) {
            bool known = false;
            for (int k = 0; k < *nh && !known; k++) known = hk[k] == game->routines[i].addr;
            if (!known) {
                port_log("port: the lifted code %s does not know the native routine %s ($%06x) - lift it again (tools/port_lift.py)\n",
                         lift_path, game->routines[i].name, game->routines[i].addr);
                return;
            }
        }
    lift_mods = lm; lift_nmods = tn;
    lift_map = calloc(0x80000, sizeof *lift_map);
    lift_n = *lm[0].count;
    for (size_t i = 0; i < lift_n; i++)
        if (lm[0].table[i].addr < 0x100000 && !(lm[0].table[i].addr & 1)) lift_map[lm[0].table[i].addr >> 1] = (LiftFn)lm[0].table[i].fn;
    pair_map = calloc(PAIR_SLOTS, sizeof *pair_map);
    size_t npair = 0;
    for (int m = 1; m < tn; m++)
        for (size_t i = 0; i < *tm[m].count && npair < PAIR_SLOTS / 2; i++) {
            void *tr = (void *)tm[m].table[i].fn;
            for (uint32_t h = pair_hash(tr); ; h++) {
                h &= PAIR_SLOTS - 1;
                if (pair_map[h].key == tr) break;
                if (!pair_map[h].key) { pair_map[h].key = tr; pair_map[h].fn = (LiftFn)lm[m].table[i].fn; npair++; break; }
            }
        }
    port_log("port: lifted code: %d modules, %zu routine(s) of the bank ROMs and of the code in RAM\n", tn, npair);
    /* Wait loops: there the program sleeps. Lifted code made with the port's list of them (port_lift.py
       --game) hands back when it arrives at one; otherwise the routines that hold one stay translated code. */
    const int *made = plat_dlsym(lib, "ngl_lift_waits");
    int waits = 0;
    for (int i = 0; game && i < game->nyield; i++) {
        if (game->yield[i] >= 0x100000 || !lift_map[game->yield[i] >> 1]) continue;
        waits++;
        if (!(made && *made)) lift_drop(lift_map[game->yield[i] >> 1]);
    }
    ngl_port_lifted = 1;
    if (made && *made) port_log("port: lifted code: %zu instruction addresses, hands back at %d wait loop instruction(s)\n", lift_n, *made);
    else port_log("port: lifted code: %zu instruction addresses, %d routine(s) with wait loops left out\n", lift_n, waits);
}

/* a wait loop instruction? (per word address below $100000; asked once per lifted routine) */
static bool lift_at_wait(uint32_t pc)
{
    static uint8_t *bit;
    if (!bit) {
        bit = calloc(0x80000, 1);
        for (uint32_t a = 0; a < 0x100000; a += 2) bit[a >> 1] = port_is_yield(a);
    }
    return bit[pc >> 1];
}

/* Runs lifted routines (and the hand-written native ones) from CPU.pc on, one after the other, until the
   program reaches code that is not lifted: a wait loop, the BIOS, the bank ROM, RAM. Costs no 68000 time. */
bool port_lift_try(void)
{
    uint32_t pc = CPU.pc & 0xFFFFFF;
    if (!lift_fn(pc) || (port_is_yield(pc) && !ngl_lift_pass)) return false;
    int64_t c0 = ng_cycles;
    ngl_lift_budget = LIFT_BUDGET;
    lift_runs++;
    for (;;) {
        ng_pc_hi = CPU.pc & 0xFF000000u;
        CPU.pc &= 0xFFFFFF;
        pc = CPU.pc;
        if (CPU.stopped || (pc & 1)) break;
        if ((pc < 0x100000 ? lift_at_wait(pc) : port_is_yield(pc)) && !ngl_lift_pass) break;   /* a wait loop: the host decides */
        if (port_hooked(pc)) { port_dispatch(pc); lift_native++; continue; }
        LiftFn fn = lift_fn(pc);
        if (!fn) break;
        fn();
        lift_routines++;
        if (ng_sr_written) break;             /* the dispatcher takes the interrupts this unmasked */
        if (ngl_lift_budget < 0) {            /* a loop that does not end: probably waits for time to pass */
            lift_drop(fn);
            if (lift_dropped++ < 20)
                port_log("port: lifted routine at %06x ran out of its budget (frame %llu) - left to the translated code\n",
                         pc, (unsigned long long)ng->frame);
            break;
        }
    }
    CPU.pc |= ng_pc_hi;
    ng_cycles = c0;
    return true;
}

/* one lifted routine from pc, for the calls native routines make into the game's code (port_call) while
   lifted code is in use */
bool port_lift_one(uint32_t pc)
{
    LiftFn fn = lift_fn(pc);
    if (!fn || (port_is_yield(pc) && !ngl_lift_pass)) return false;
    ngl_lift_budget = LIFT_BUDGET;
    fn();
    lift_routines++;
    if (ngl_lift_budget < 0) {
        lift_drop(fn);
        if (lift_dropped++ < 20)
            port_log("port: lifted routine at %06x ran out of its budget (frame %llu) - left to the translated code\n",
                     pc, (unsigned long long)ng->frame);
    }
    return true;
}

void port_init(const char *set, uint32_t prom_hash)
{
    const char *e = getenv("NGL_YIELD");  /* experiments: hex addresses of wait loop instructions, comma separated */
    while (e && *e && n_env_yield < 32) {
        char *end;
        env_yield[n_env_yield++] = (uint32_t)strtoul(e, &end, 16);
        e = *end == ',' ? end + 1 : "";
    }
    for (size_t i = 0; i < sizeof games / sizeof *games; i++)
        if (!strcasecmp(games[i]->set, set) && games[i]->prom_hash == prom_hash) game = games[i];
    if ((ngl_untimed || ngl_port) && !game)
        port_log("port: no port data for %s (P-ROM hash %08x)%s\n", set, prom_hash,
                 ngl_untimed && !n_env_yield ? " - untimed mode needs wait loops (NGL_YIELD)" : "");
    if (!game || !ngl_port) return;
    hook_idx = calloc(0x80000, 1);
    stat = calloc((size_t)game->nroutines, sizeof *stat);
    for (int i = 0; i < game->nroutines && i < 255; i++)
        if (game->routines[i].addr < 0x100000) hook_idx[game->routines[i].addr >> 1] = (uint8_t)(i + 1);
    port_log("port: %s, %d native routine(s)%s\n", game->set, game->nroutines, ngl_port_check ? ", checking every call" : "");
    if (lift_path) lift_load();
}

bool port_is_yield(uint32_t pc)
{
    pc &= 0xFFFFFF;
    for (int i = 0; i < n_env_yield; i++) if (env_yield[i] == pc) return true;
    if (n_env_yield || !game) return false;
    for (int i = 0; i < game->nyield; i++) if (game->yield[i] == pc) return true;
    return false;
}

bool port_hooked(uint32_t pc)
{
    return hook_idx && !in_reference && pc < 0x100000 && !(pc & 1) && hook_idx[pc >> 1];
}

void port_call(uint32_t addr, uint32_t ret)
{
    ng_push32(ret | ng_pc_hi);
    CPU.pc = addr;
    if (!recomp_run_until_return(!in_reference))
        port_log("port: call of %06x did not return (frame %llu)\n", addr, (unsigned long long)ng->frame);
    CPU.pc &= 0xFFFFFF;
}

/* native code: go on in the original code at addr until the routine the native code replaces returns (the
   return address is on the stack as at its entry) */
void port_tail(uint32_t addr)
{
    CPU.pc = addr;
    if (!recomp_run_until_return(!in_reference))
        port_log("port: tail at %06x did not return (frame %llu)\n", addr, (unsigned long long)ng->frame);
    CPU.pc &= 0xFFFFFF;
}

void port_untested(const char *what)
{
    port_log("port: first use of a path no test run has covered: %s (frame %llu)\n", what, (unsigned long long)ng->frame);
}

void port_probed(const char *what)
{
    port_log("port: first use in a real run of a path only compared with constructed inputs: %s (frame %llu)\n", what,
             (unsigned long long)ng->frame);
}

#define WRAM 0x100000u
#define WRAM_SIZE 0x10000u
static uint8_t ram0[WRAM_SIZE], ramn[WRAM_SIZE];

static void report(const PortRoutine *r, const ng_cpu_t *n, const ng_cpu_t *o, uint32_t sp_lo, uint32_t sp_hi)
{
    static int shown;
    if (shown++ >= 20) return;
    port_log("PORT MISMATCH %s ($%06x), frame %llu (native / original)\n", r->name, r->addr, (unsigned long long)ng->frame);
    for (int i = 0; i < 8; i++) {
        if (n->d[i] != o->d[i] && !(r->ignore & PORT_IGN_D(i))) port_log("   D%d %08x / %08x\n", i, n->d[i], o->d[i]);
        if (n->a[i] != o->a[i] && !(r->ignore & PORT_IGN_A(i))) port_log("   A%d %08x / %08x\n", i, n->a[i], o->a[i]);
    }
    if ((n->pc ^ o->pc) & 0xFFFFFF) port_log("   PC %06x / %06x\n", n->pc & 0xFFFFFF, o->pc & 0xFFFFFF);
    if (!(r->ignore & PORT_IGN_FLAGS) && (n->x != o->x || n->n != o->n || n->z != o->z || n->v != o->v || n->c != o->c))
        port_log("   XNZVC %d%d%d%d%d / %d%d%d%d%d\n", n->x, n->n, n->z, n->v, n->c, o->x, o->n, o->z, o->v, o->c);
    int k = 0;
    for (uint32_t a = 0; a < WRAM_SIZE && k < 8; a++) {
        if (ramn[a] == ngl_ram[WRAM + a]) continue;
        if ((r->ignore & PORT_IGN_STACK) && WRAM + a >= sp_lo && WRAM + a < sp_hi) continue;
        port_log("   RAM %06x: %02x / %02x\n", WRAM + a, ramn[a], ngl_ram[WRAM + a]);
        k++;
    }
}

/* ---------- constructed inputs (--port-probe) ----------
 * Paths of a native routine that no test run reaches cannot be checked by --port-check. Here the game runs the
 * original code, and at every call of a routine that has a native version the game's probe function changes
 * registers and RAM into an input that takes such a path; native routine and original run from it and are
 * compared like in the checker, and the state of the real call comes back. The markers PORT_UNTESTED and
 * PORT_PROBED count the comparisons their paths took part in. */
int ngl_port_probe, ngl_port_probing;
static uint32_t rnd_state = 0x2545F491u;
uint32_t port_rnd(void) { rnd_state ^= rnd_state << 13; rnd_state ^= rnd_state >> 17; rnd_state ^= rnd_state << 5; return rnd_state; }
typedef struct { const char *what; uint64_t same, differ, none; } Mark;
static Mark marks[96]; static int nmarks;
static Mark *cur[16]; static int ncur;
static uint64_t probe_same, probe_differ, probe_none;

void port_probe_mark(const char *what)
{
    Mark *m = NULL;
    for (int i = 0; i < nmarks && !m; i++) if (marks[i].what == what || !strcmp(marks[i].what, what)) m = &marks[i];
    if (!m) { if (nmarks == 96) return; m = &marks[nmarks++]; m->what = what; }
    for (int i = 0; i < ncur; i++) if (cur[i] == m) return;
    if (ncur < 16) cur[ncur++] = m;
}

static void probe(uint32_t pc)
{
    static uint8_t ramp[WRAM_SIZE];
    for (int v = 0; ; v++) {
        ng_cpu_t p0 = CPU; uint32_t hi0 = ng_pc_hi; int64_t c0 = ng_cycles; uint64_t i0 = ng_icount;
        uint32_t bank0 = ng->prom_bank, base0 = ng->prom_bank_base;
#define PROBE_BACK() do { CPU = s0; ng_pc_hi = hi0; ng_cycles = c0; ng_icount = i0; \
                          if (ng->prom_bank_base != base0) { ng->prom_bank = bank0; cart_set_bank_base(base0); } } while (0)
        if (v == 0) {                             /* variant -1 only asks whether there are any */
            if (!game->probe(pc, -1)) return;
            memcpy(ramp, ngl_ram + WRAM, WRAM_SIZE);
        }
        /* an input that mostly ends in code that does not return (an error trap, say) costs millions of
           instructions every time: given up after a few */
        static uint32_t gave_up[64]; static int ngave;
        static struct { uint32_t key; uint32_t none, done; } tries[256];
        uint32_t key = pc << 4 | (uint32_t)(v & 15), slot = (pc >> 1 ^ (uint32_t)v * 131) & 255;
        if (tries[slot].key != key) { tries[slot].key = key; tries[slot].none = tries[slot].done = 0; }
        bool skip = tries[slot].none > 8 + tries[slot].done / 16;
        if (skip) {
            bool said = false;
            for (int i = 0; i < ngave; i++) said |= gave_up[i] == key;
            if (!said && ngave < 64) {
                gave_up[ngave++] = key;
                port_log("port: constructed input %d at $%06x mostly does not return - given up (frame %llu)\n", v, pc,
                         (unsigned long long)ng->frame);
            }
        }
        uint32_t target = game->probe(pc, v);
        if (!target) return;
        if (skip) target = 0xFFFFFF;                  /* no routine: only puts the state back */
        const PortRoutine *r = target < 0x100000 && hook_idx[target >> 1] ? &game->routines[hook_idx[target >> 1] - 1] : NULL;
        if (r) {
            CPU.pc = target;
            ng_cpu_t s0 = CPU;
            memcpy(ram0, ngl_ram + WRAM, WRAM_SIZE);
            depth++; ngl_port_probing = 1; ncur = 0;
            ngl_verify = 1; ngl_port_bank_through = 1; recomp_io_reset();
            r->fn();
            const void *log; size_t bytes;
            int nw = recomp_io_writes(&log, &bytes), nw2 = -1;
            static uint8_t iolog_n[65536 * 12]; size_t bytes_n = bytes;
            if (nw > 0 && bytes <= sizeof iolog_n) memcpy(iolog_n, log, bytes);
            ng_cpu_t sn = CPU;
            memcpy(ramn, ngl_ram + WRAM, WRAM_SIZE);
            memcpy(ngl_ram + WRAM, ram0, WRAM_SIZE);
            PROBE_BACK();
            bool ok = false;
            if (nw >= 0) {
                recomp_io_reset();
                in_reference = true;
                ok = recomp_run_until_return(false);
                in_reference = false;
                nw2 = recomp_io_writes(&log, &bytes);
            }
            ngl_verify = 0; ngl_port_bank_through = 0; ngl_port_probing = 0; depth--;
            CPU.pc &= 0xFFFFFF;
            int res;
            if (nw < 0 || nw2 < 0 || !ok) res = -1;
            else {
                uint32_t sp_hi = CPU.a[7] & 0xFFFFFF, sp_lo = sp_hi > WRAM + 0x400 ? sp_hi - 0x400 : WRAM;
                bool bad = ((sn.pc ^ CPU.pc) & 0xFFFFFF) != 0;
                for (int i = 0; i < 8; i++) {
                    if (sn.d[i] != CPU.d[i] && !(r->ignore & PORT_IGN_D(i))) bad = true;
                    if (sn.a[i] != CPU.a[i] && !(r->ignore & PORT_IGN_A(i))) bad = true;
                }
                if (!(r->ignore & PORT_IGN_FLAGS) && (sn.x != CPU.x || sn.n != CPU.n || sn.z != CPU.z || sn.v != CPU.v || sn.c != CPU.c))
                    bad = true;
                if (memcmp(ramn, ngl_ram + WRAM, WRAM_SIZE))
                    for (uint32_t a = 0; a < WRAM_SIZE && !bad; a++)
                        if (ramn[a] != ngl_ram[WRAM + a] && !((r->ignore & PORT_IGN_STACK) && WRAM + a >= sp_lo && WRAM + a < sp_hi))
                            bad = true;
                bool io_bad = nw != nw2 || (nw > 0 && (bytes != bytes_n || memcmp(iolog_n, log, bytes)));
                res = bad || io_bad;
                if (res) {
                    static int shown;
                    if (shown++ < 20) {
                        port_log("port: constructed input %d at $%06x:\n", v, pc);
                        for (int i = 0; i < ncur; i++) port_log("   on the path: %s\n", cur[i]->what);
                        report(r, &sn, &CPU, sp_lo, sp_hi);
                        if (io_bad) port_log("   writes outside the RAM differ (%d / %d)\n", nw, nw2);
                    }
                }
            }
            tries[slot].done++; if (res < 0) tries[slot].none++;
            if (res < 0) probe_none++; else if (res) probe_differ++; else probe_same++;
            for (int i = 0; i < ncur; i++) { if (res < 0) cur[i]->none++; else if (res) cur[i]->differ++; else cur[i]->same++; }
            ncur = 0;
        }
        memcpy(ngl_ram + WRAM, ramp, WRAM_SIZE);
        { ng_cpu_t s0 = p0; PROBE_BACK(); }
    }
}

bool port_dispatch(uint32_t pc)
{
    if (!port_hooked(pc)) return false;
    if (ngl_port_probe && !depth) { if (game->probe) probe(pc); return false; }
    int idx = hook_idx[pc >> 1] - 1;
    const PortRoutine *r = &game->routines[idx];
    Stat *st = &stat[idx];
    st->calls++;
    if (!ngl_port_check || depth) { r->fn(); return true; }

    /* check: native first, then the original from the same state. While verifying, writes outside the RAM are
       not carried out but logged; reads are (a cartridge's bank ROM is read all the time, and the hardware
       registers give both runs the same values). */
    depth++;
    ng_cpu_t s0 = CPU; uint32_t hi0 = ng_pc_hi; int64_t c0 = ng_cycles; uint64_t i0 = ng_icount;
    uint32_t bank0 = ng->prom_bank, base0 = ng->prom_bank_base;   /* the bank register is switched while verifying */
#define BANK_BACK() do { if (ng->prom_bank_base != base0) { ng->prom_bank = bank0; cart_set_bank_base(base0); } } while (0)
    memcpy(ram0, ngl_ram + WRAM, WRAM_SIZE);
    ngl_verify = 1; ngl_port_bank_through = 1; recomp_io_reset();
    r->fn();
    const void *log; size_t bytes;
    int nw = recomp_io_writes(&log, &bytes);
    static uint8_t iolog_n[65536 * 12]; size_t bytes_n = bytes;
    if (nw > 0 && bytes <= sizeof iolog_n) memcpy(iolog_n, log, bytes);
    ng_cpu_t sn = CPU;
    memcpy(ramn, ngl_ram + WRAM, WRAM_SIZE);

    memcpy(ngl_ram + WRAM, ram0, WRAM_SIZE);
    CPU = s0; ng_pc_hi = hi0; ng_cycles = c0; ng_icount = i0;
    BANK_BACK();
    bool ok = false; int nw2 = -1;
    if (nw >= 0) {
        recomp_io_reset();
        in_reference = true;
        ok = recomp_run_until_return(false);
        in_reference = false;
        nw2 = recomp_io_writes(&log, &bytes);
    }
    ngl_verify = 0; ngl_port_bank_through = 0;
    if (nw < 0 || nw2 < 0 || !ok) {           /* cannot be compared: run the native routine for real */
        memcpy(ngl_ram + WRAM, ram0, WRAM_SIZE);
        CPU = s0; ng_pc_hi = hi0; ng_cycles = c0; ng_icount = i0;
        BANK_BACK();
        st->unchecked++;
        depth--;
        r->fn();
        return true;
    }
    CPU.pc &= 0xFFFFFF;
    st->checked++;
    /* stack area the routine has left: below the stack pointer it returns with */
    uint32_t sp_hi = CPU.a[7] & 0xFFFFFF, sp_lo = sp_hi > WRAM + 0x400 ? sp_hi - 0x400 : WRAM;
    bool bad = ((sn.pc ^ CPU.pc) & 0xFFFFFF) != 0;
    for (int i = 0; i < 8; i++) {
        if (sn.d[i] != CPU.d[i] && !(r->ignore & PORT_IGN_D(i))) bad = true;
        if (sn.a[i] != CPU.a[i] && !(r->ignore & PORT_IGN_A(i))) bad = true;
    }
    if (!(r->ignore & PORT_IGN_FLAGS) && (sn.x != CPU.x || sn.n != CPU.n || sn.z != CPU.z || sn.v != CPU.v || sn.c != CPU.c))
        bad = true;
    if (memcmp(ramn, ngl_ram + WRAM, WRAM_SIZE)) {
        for (uint32_t a = 0; a < WRAM_SIZE && !bad; a++)
            if (ramn[a] != ngl_ram[WRAM + a] && !((r->ignore & PORT_IGN_STACK) && WRAM + a >= sp_lo && WRAM + a < sp_hi))
                bad = true;
    }
    bool io_bad = nw != nw2 || (nw > 0 && (bytes != bytes_n || memcmp(iolog_n, log, bytes)));
    if (bad || io_bad) {
        st->mismatch++;
        report(r, &sn, &CPU, sp_lo, sp_hi);
        if (io_bad) {
            static int shown;
            if (shown++ < 10) port_log("   writes outside the RAM differ (%d / %d)\n", nw, nw2);
        }
    }
    if (nw2 > 0) {                            /* the writes have not happened yet: the original once more, for real */
        memcpy(ngl_ram + WRAM, ram0, WRAM_SIZE);
        CPU = s0; ng_pc_hi = hi0; ng_cycles = c0; ng_icount = i0;
        BANK_BACK();
        in_reference = true;
        recomp_run_until_return(false);
        in_reference = false;
        CPU.pc &= 0xFFFFFF;
    }
    depth--;
    return true;                              /* the original's result stays */
}

int port_tick_vblanks(int *normal)
{
    if (!game || !game->tick_addr) return 0;
    if (normal) *normal = game->tick_normal;
    return ng->ram[game->tick_addr & 0x1FFFFF];
}

void port_frame_start(void)
{
    if (ngl_port_render && ngl_port && game && game->frame_start) game->frame_start();
}

void port_stats(void)
{
    pr_stats();
    if (lift_map)
        port_log("port: lifted code: %llu runs, %llu routine entries, %llu native routine calls in them, %llu routine(s) dropped\n",
                 (unsigned long long)lift_runs, (unsigned long long)lift_routines, (unsigned long long)lift_native,
                 (unsigned long long)lift_dropped);
    if (ngl_port_only)
        port_log("port: lifted code only, no translation loaded: %llu instruction(s) run by the 68000 interpreter\n", ngl_interp_count);
    if (!game || !ngl_port) return;
    if (ngl_port_probe) {
        port_log("port: constructed inputs: %llu compared, %llu mismatches, %llu not comparable\n",
                 (unsigned long long)(probe_same + probe_differ), (unsigned long long)probe_differ, (unsigned long long)probe_none);
        for (int i = 0; i < nmarks; i++)
            port_log("port: probe  %-56s %llu compared, %llu mismatches, %llu not comparable\n", marks[i].what,
                     (unsigned long long)(marks[i].same + marks[i].differ), (unsigned long long)marks[i].differ,
                     (unsigned long long)marks[i].none);
        return;
    }
    for (int i = 0; i < game->nroutines; i++) {
        const PortRoutine *r = &game->routines[i];
        if (ngl_port_check)
            port_log("port: %-24s $%06x  %llu calls, %llu checked, %llu mismatches, %llu unchecked\n", r->name, r->addr,
                     (unsigned long long)stat[i].calls, (unsigned long long)stat[i].checked,
                     (unsigned long long)stat[i].mismatch, (unsigned long long)stat[i].unchecked);
        else
            port_log("port: %-24s $%06x  %llu calls\n", r->name, r->addr, (unsigned long long)stat[i].calls);
    }
}
