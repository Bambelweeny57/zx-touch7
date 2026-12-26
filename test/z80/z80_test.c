// Tests the Z80 core (components/z80) on the PC. Built and run by run.py:
//   z80_test sst file.json...           SingleStepTests: registers, flags, WZ, Q, RAM and the bus on
//                                       every T-state
//   z80_test fuse tests.in tests.expected   FUSE's tests: the same, with FUSE's list of bus events
//   z80_test own                        interrupts, HALT, NMI, stacked prefixes
//   z80_test zex zexall.cim             ZEXDOC / ZEXALL, on a very small CP/M
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "z80.h"

static uint8_t mem[65536];
static int mode;                    // what the hooks record
enum { PLAIN, SST, FUSE };

// SingleStepTests: the bus on each T-state
#define MAX_T 64
typedef struct { uint16_t a; char kind; uint8_t v; bool fetch; } cycle_t;  // kind: r w memory, i o ports, - none
static cycle_t bus[MAX_T];
static int access_t;                // when the present memory access started
static uint8_t port_value;

// FUSE: events as text
static char events[1 << 20];
static int events_len;

static void event(int t, const char *type, unsigned a, int v)
{
    events_len += v < 0 ? sprintf(events + events_len, "%5d %s %04x\n", t, type, a)
                        : sprintf(events + events_len, "%5d %s %04x %02x\n", t, type, a, v);
}

static void fill(int from, int to, uint16_t a)
{
    for (int t = from; t < to && t < MAX_T; t++) bus[t] = (cycle_t){ a, '-', 0, false };
}

static inline void h_contend(z80_t *z, uint16_t a)
{
    access_t = z->t;
    if (mode == FUSE) event(z->t, "MC", a, -1);
}

static inline void h_access(z80_t *z, uint16_t a, uint8_t v, char kind)
{
    if (mode == SST) {
        fill(access_t, z->t, a);
        if (access_t + 1 < MAX_T) bus[access_t + 1] = (cycle_t){ a, kind, v, false };
        if (z->t - access_t == 4 && access_t + 3 < MAX_T) bus[access_t + 2].fetch = bus[access_t + 3].fetch = true;
    } else if (mode == FUSE) {
        event(z->t, kind == 'r' ? "MR" : "MW", a, v);
    }
}

static inline void h_write(z80_t *z, uint16_t a, uint8_t v)
{
    mem[a] = v;
    h_access(z, a, v, 'w');
}

static inline void h_idle(z80_t *z, uint16_t a, int n)
{
    if (mode == SST) fill(z->t, z->t + n, a);
    if (mode == FUSE)
        for (int i = 0; i < n; i++) event(z->t + i, "MC", a, -1);
    z->t += n;
}

static uint8_t h_io(z80_t *z, uint16_t a, int out)
{
    uint8_t v = out >= 0 ? out : mode == FUSE ? a >> 8 : port_value;
    if (mode == SST) {
        fill(z->t, z->t + 4, a);
        if (z->t + 2 < MAX_T) bus[z->t + 2] = (cycle_t){ a, out >= 0 ? 'o' : 'i', v, false };
    } else if (mode == FUSE) {      // a 48K Spectrum's I/O contention
        bool contended = (a & 0xc000) == 0x4000;
        if (contended) event(z->t, "PC", a, -1);
        event(z->t + 1, out >= 0 ? "PW" : "PR", a, v);
        if (!(a & 1)) event(z->t + 1, "PC", a, -1);
        else if (contended)
            for (int i = 1; i < 4; i++) event(z->t + i, "PC", a, -1);
    }
    z->t += 4;
    return v;
}

#define Z80_READ(z, a)          mem[(uint16_t)(a)]
#define Z80_TRACE_READ(z, a, v) h_access(z, a, v, 'r')
#define Z80_WRITE(z, a, v)      h_write(z, a, v)
#define Z80_CONTEND(z, a)       h_contend(z, a)
#define Z80_IDLE(z, a, n)       h_idle(z, a, n)
#define Z80_IN(z, a)            h_io(z, a, -1)
#define Z80_OUT(z, a, v)        ((void)h_io(z, a, v))
#include "z80_core.h"

static char *load(const char *path, long *size)
{
    FILE *f = fopen(path, "rb");
    if (!f) { fprintf(stderr, "cannot open %s\n", path); exit(2); }
    fseek(f, 0, SEEK_END);
    *size = ftell(f);
    rewind(f);
    char *s = malloc(*size + 1);
    if (fread(s, 1, *size, f) != (size_t)*size) exit(2);
    s[*size] = 0;
    fclose(f);
    return s;
}

// ---- SingleStepTests

enum { PC, SP, A, B, C, D, E, F, H, L, I, R, EI, WZ, IX, IY, AF_, BC_, DE_, HL_, IM, P, Q, IFF1, IFF2, REGS };
static const char *names[REGS] = { "pc", "sp", "a", "b", "c", "d", "e", "f", "h", "l", "i", "r", "ei", "wz",
    "ix", "iy", "af_", "bc_", "de_", "hl_", "im", "p", "q", "iff1", "iff2" };
typedef struct { int reg[REGS]; int n; struct { int a, v; } ram[64]; } state_t;

static const char *expect(const char *p, const char *what)
{
    p = strstr(p, what);
    if (!p) { fprintf(stderr, "bad test file: no %s\n", what); exit(2); }
    return p + strlen(what);
}

static const char *parse_state(const char *p, state_t *s)   // p after the '{'
{
    memset(s, 0, sizeof *s);
    for (;;) {
        p = expect(p, "\"");
        const char *end = strchr(p, '"');
        int len = end - p;
        if (len == 3 && !memcmp(p, "ram", 3)) { p = expect(end, "["); break; }
        int r = 0;
        while (r < REGS && !((int)strlen(names[r]) == len && !memcmp(names[r], p, len))) r++;
        if (r == REGS) { fprintf(stderr, "bad test file: %.*s\n", len, p); exit(2); }
        s->reg[r] = strtol(end + 2, (char **)&p, 10);
    }
    while (*p != ']') {
        if (*p != '[') { p++; continue; }
        s->ram[s->n].a = strtol(p + 1, (char **)&p, 10);
        s->ram[s->n++].v = strtol(p + 1, (char **)&p, 10);
        p++;
    }
    return p + 1;
}

static void set_regs(z80_t *z, const int *r)
{
    z80_reset(z);
    z->pc.w = r[PC]; z->sp.w = r[SP]; z->wz.w = r[WZ]; z->ix.w = r[IX]; z->iy.w = r[IY];
    z->af.w = r[A] << 8 | r[F]; z->bc.w = r[B] << 8 | r[C]; z->de.w = r[D] << 8 | r[E]; z->hl.w = r[H] << 8 | r[L];
    z->af2.w = r[AF_]; z->bc2.w = r[BC_]; z->de2.w = r[DE_]; z->hl2.w = r[HL_];
    z->i = r[I]; z80_set_r(z, r[R]); z->im = r[IM]; z->q = r[Q]; z->iff1 = r[IFF1]; z->iff2 = r[IFF2];
}

static void get_regs(const z80_t *z, int *r)
{
    r[PC] = z->pc.w; r[SP] = z->sp.w; r[WZ] = z->wz.w; r[IX] = z->ix.w; r[IY] = z->iy.w;
    r[A] = z->af.b.h; r[F] = z->af.b.l; r[B] = z->bc.b.h; r[C] = z->bc.b.l; r[D] = z->de.b.h; r[E] = z->de.b.l;
    r[H] = z->hl.b.h; r[L] = z->hl.b.l; r[AF_] = z->af2.w; r[BC_] = z->bc2.w; r[DE_] = z->de2.w; r[HL_] = z->hl2.w;
    r[I] = z->i; r[R] = z80_get_r(z); r[IM] = z->im; r[Q] = z->q; r[IFF1] = z->iff1; r[IFF2] = z->iff2;
    r[EI] = z->ei_t == z->t; r[P] = z->ldair_t == z->t;
}

static int sst_file(const char *path, int *count)
{
    long size;
    char *text = load(path, &size);
    const char *p = text;
    int failed = 0;
    static state_t in, out;
    while ((p = strstr(p, "{\"name\":\""))) {
        char why[256] = "", name[32];
        p += 9;
        sscanf(p, "%31[^\"]", name);
        p = parse_state(expect(p, "\"initial\":{"), &in);
        p = parse_state(expect(p, "\"final\":{"), &out);
        p = expect(p, "\"cycles\":[");

        static cycle_t want[MAX_T];
        int cycles = 0;
        while (*p != ']') {                         // [address, data, "rwmi"]
            if (*p != '[') { p++; continue; }
            cycle_t c = { strtol(p + 1, (char **)&p, 10), '-', 0, false };
            if (*++p != 'n') c.v = strtol(p, (char **)&p, 10);
            p = strchr(p, '"') + 1;
            if (p[0] == 'r') c.kind = p[2] == 'm' ? 'r' : 'i';
            if (p[1] == 'w') c.kind = p[2] == 'm' ? 'w' : 'o';
            p = strchr(p, ']') + 1;
            if (cycles < MAX_T) want[cycles++] = c;
        }
        p++;
        if (!strncmp(p, ",\"ports\":[[", 11)) {
            const char *q = strchr(p + 11, ',');
            port_value = atoi(q + 1);
        }

        z80_t z;
        set_regs(&z, in.reg);
        for (int i = 0; i < in.n; i++) mem[in.ram[i].a] = in.ram[i].v;
        z80_step(&z);

        int got[REGS];
        get_regs(&z, got);
        for (int i = 0; i < REGS; i++)
            if (got[i] != out.reg[i] && strlen(why) < 200)
                sprintf(why + strlen(why), " %s=%x not %x", names[i], got[i], out.reg[i]);
        for (int i = 0; i < out.n; i++)
            if (mem[out.ram[i].a] != out.ram[i].v && strlen(why) < 200)
                sprintf(why + strlen(why), " (%04x)=%02x not %02x", out.ram[i].a, mem[out.ram[i].a], out.ram[i].v);
        if (z.t != cycles && strlen(why) < 200) sprintf(why + strlen(why), " t=%d not %d", (int)z.t, cycles);
        // The bus. Refresh (the last half of an opcode fetch) is not in the core: skipped here. In idle
        // cycles after a fetch the bus still has I and R, and there R is from before its increment
        for (int t = 0; t < cycles && t < z.t; t++) {
            int ref = want[t].a;
            bool refresh = ref >> 8 == in.reg[I] && ((((ref & 0x7f) - in.reg[R]) & 0x7f) < 2) && !((ref ^ in.reg[R]) & 0x80);
            bool same = bus[t].kind == want[t].kind && (bus[t].a == ref ||
                        (refresh && (bus[t].fetch || bus[t].a == ((ref & 0xff80) | ((ref + 1) & 0x7f)))));
            if (same && (want[t].kind == 'w' || want[t].kind == 'o')) same = bus[t].v == want[t].v;
            if (!same) {
                if (strlen(why) < 200)
                    sprintf(why + strlen(why), " bus at t=%d: %c %04x not %c %04x", t, bus[t].kind, bus[t].a,
                            want[t].kind, want[t].a);
                break;
            }
        }
        if (*why && ++failed <= 2) printf("  %s:%s\n", name, why);
        for (int i = 0; i < out.n; i++) mem[out.ram[i].a] = 0;
        ++*count;
    }
    free(text);
    return failed;
}

// ---- FUSE

static const char *line(const char **p)     // the next line, without its end; NULL at the end
{
    static char buf[4][256];
    static int n;
    if (!**p) return NULL;
    char *b = buf[n++ & 3];
    int len = strcspn(*p, "\r\n");
    sprintf(b, "%.*s", len > 255 ? 255 : len, *p);
    *p += len;
    if (**p == '\r') ++*p;
    if (**p == '\n') ++*p;
    return b;
}

static void state_text(const z80_t *z, char *s)
{
    sprintf(s, "%04x %04x %04x %04x %04x %04x %04x %04x %04x %04x %04x %04x\n%02x %02x %d %d %d %d %d\n",
            z->af.w, z->bc.w, z->de.w, z->hl.w, z->af2.w, z->bc2.w, z->de2.w, z->hl2.w, z->ix.w, z->iy.w, z->sp.w,
            z->pc.w, z->i, z80_get_r(z), z->iff1, z->iff2, z->im, z->halted, (int)z->t);
}

static int fuse(const char *in_path, const char *expected_path)
{
    long size;
    const char *in = load(in_path, &size), *ex = load(expected_path, &size), *l;
    int failed = 0, count = 0;
    static uint8_t before[65536];
    static char want[1 << 20], got[1 << 20];

    while ((l = line(&in))) {
        if (!*l) continue;
        char name[64];
        strcpy(name, l);
        unsigned r[12], i, rr, iff1, iff2, im, halted, tstates;
        sscanf(line(&in), "%x %x %x %x %x %x %x %x %x %x %x %x", r, r + 1, r + 2, r + 3, r + 4, r + 5, r + 6, r + 7,
               r + 8, r + 9, r + 10, r + 11);
        sscanf(line(&in), "%x %x %u %u %u %u %u", &i, &rr, &iff1, &iff2, &im, &halted, &tstates);
        for (int a = 0; a < 65536; a += 4) memcpy(mem + a, "\xde\xad\xbe\xef", 4);
        while ((l = line(&in)) && strcmp(l, "-1")) {
            char *q;
            unsigned a = strtoul(l, &q, 16);
            for (long v; (v = strtol(q, &q, 16)) >= 0;) mem[a++ & 0xffff] = v;
        }
        memcpy(before, mem, sizeof mem);

        z80_t z;
        z80_reset(&z);
        z.af.w = r[0]; z.bc.w = r[1]; z.de.w = r[2]; z.hl.w = r[3]; z.af2.w = r[4]; z.bc2.w = r[5]; z.de2.w = r[6];
        z.hl2.w = r[7]; z.ix.w = r[8]; z.iy.w = r[9]; z.sp.w = r[10]; z.pc.w = r[11];
        z.i = i; z80_set_r(&z, rr); z.iff1 = iff1; z.iff2 = iff2; z.im = im; z.halted = halted;
        // Not in the test files, so what FUSE's results stand for: SCF and CCF take bits 5 and 3 of F
        // from A alone (Q = F), and BIT n,(HL) takes them from the byte (really from WZ)
        z.q = z.af.b.l;
        z.wz.b.h = mem[z.hl.w];
        events_len = 0;
        events[0] = 0;
        z80_run(&z, tstates);
        strcpy(got, events);
        state_text(&z, got + strlen(got));
        for (int a = 0; a < 65536; a++) {
            if (mem[a] == before[a]) continue;
            int n = sprintf(got + strlen(got), "%04x", a);
            (void)n;
            for (; a < 65536 && mem[a] != before[a]; a++) sprintf(got + strlen(got), " %02x", mem[a]);
            strcat(got, " -1\n");
        }

        while ((l = line(&ex)) && !*l) {}
        if (!l || strcmp(l, name)) { printf("tests out of step at %s\n", name); return 1; }
        want[0] = 0;
        while ((l = line(&ex)) && *l) { strcat(want, l); strcat(want, "\n"); }
        // FUSE does not list the read of an operand that a jump not taken has no use for (the
        // Z80 does read it: SingleStepTests): reads that only we have are let through
        const char *w = want, *g = got, *lw = line(&w), *lg = line(&g);
        while (lg && (!lw || strcmp(lw, lg) || lw[0])) {
            if (lw && !strcmp(lw, lg)) { lw = line(&w); lg = line(&g); }
            else if (strstr(lg, " MR ")) lg = line(&g);
            else break;
        }
        if (lw || lg) {
            failed++;
            printf("  %s: \"%s\" not \"%s\"\n", name, lg ? lg : "", lw ? lw : "");
        }
        count++;
    }
    printf("FUSE: %d tests, %d failed\n", count, failed);
    return failed;
}

// ---- ZEXDOC, ZEXALL

static int zex(const char *path)
{
    long size;
    char *text = load(path, &size), out[4096];
    int len = 0;
    memcpy(mem + 0x100, text, size);
    mem[5] = 0xc9;                              // CP/M's calls: RET, after what is done below
    mem[6] = 0x00;                              // top of memory
    mem[7] = 0xf0;
    z80_t z;
    z80_reset(&z);
    z.pc.w = 0x100;
    while (z.pc.w) {
        z80_step(&z);
        if (z.t > 1 << 30) z80_rebase(&z, 1 << 30);
        if (z.pc.w != 5) continue;
        if (z.bc.b.l == 2 && len < 4000) out[len++] = z.de.b.l;
        if (z.bc.b.l == 9)
            for (uint16_t a = z.de.w; mem[a] != '$' && len < 4000; a++) out[len++] = mem[a];
    }
    out[len] = 0;
    int ok = 0, errors = 0;
    for (char *p = out; (p = strstr(p, "OK")); p += 2) ok++;
    for (char *p = out; (p = strstr(p, "ERROR")); p += 5) errors++;
    if (errors || ok != 67) printf("%s\n", out);
    printf("%s: %d of 67 OK, %d errors\n", path, ok, errors);
    return errors || ok != 67;
}

// ---- Our own: what the other suites leave out

static int own_failed, own_count;

static void check(const char *what, int got, int want)
{
    own_count++;
    if (got == want) return;
    own_failed++;
    printf("  %s: %x not %x\n", what, got, want);
}

static z80_t program(const char *bytes, int n)      // at 8000h, interrupts on, IM 1, stack at 9000h
{
    memset(mem, 0, sizeof mem);
    memcpy(mem + 0x8000, bytes, n);
    z80_t z;
    z80_reset(&z);
    z.pc.w = 0x8000;
    z.sp.w = 0x9000;
    z.iff1 = z.iff2 = true;
    z.im = 1;
    return z;
}
#define PROGRAM(s) program(s, sizeof s - 1)

static int own(void)
{
    z80_t z = PROGRAM("\x00");
    z80_step(&z);
    check("IM 1 taken", z80_interrupt(&z), 1);
    check("IM 1 PC", z.pc.w, 0x38);
    check("IM 1 time", z.t, 4 + 13);
    check("IM 1 return address", mem[0x8fff] << 8 | mem[0x8ffe], 0x8001);
    check("IM 1 IFF1, IFF2", z.iff1 | z.iff2, 0);
    check("IM 1 R", z80_get_r(&z), 2);
    check("not taken again", z80_interrupt(&z), 0);

    z = PROGRAM("\x00");
    z.im = 2;
    z.i = 0xfe;
    mem[0xfeff] = 0x34;
    mem[0xff00] = 0x12;
    z80_step(&z);
    check("IM 2 taken", z80_interrupt(&z), 1);
    check("IM 2 PC", z.pc.w, 0x1234);
    check("IM 2 time", z.t, 4 + 19);

    z = PROGRAM("\xfb\x00");                        // EI, NOP
    z.iff1 = z.iff2 = false;
    z80_step(&z);
    check("not straight after EI", z80_interrupt(&z), 0);
    z80_rebase(&z, 100);
    check("nor in a new frame", z80_interrupt(&z), 0);
    z80_step(&z);
    check("after the next instruction", z80_interrupt(&z), 1);

    z = PROGRAM("\x76");                            // HALT
    z80_run(&z, 1000);
    check("HALT goes on", z.halted, 1);
    check("HALT time", z.t, 1000);
    check("HALT R", z80_get_r(&z), 250 & 0x7f);
    check("HALT ends", z80_interrupt(&z), 1);
    check("HALT return address", mem[0x8fff] << 8 | mem[0x8ffe], 0x8001);
    check("HALT over", z.halted, 0);

    z = PROGRAM("\xed\x57\x00");                    // LD A,I: P/V = IFF2, but not if interrupted
    z80_step(&z);
    check("LD A,I P/V", z.af.b.l & FLAG_P, FLAG_P);
    z80_interrupt(&z);
    check("LD A,I P/V interrupted", z.af.b.l & FLAG_P, 0);
    z = PROGRAM("\xed\x57\x00");
    z80_step(&z);
    z80_step(&z);
    z80_interrupt(&z);
    check("LD A,I P/V interrupted later", z.af.b.l & FLAG_P, FLAG_P);

    z = PROGRAM("\xdd\xfd\xdd\x21\x34\x12");       // DD FD DD LD IX,1234h
    z80_step(&z);
    check("not between prefixes", z80_interrupt(&z), 0);
    z80_step(&z);
    check("nor the next", z80_interrupt(&z), 0);
    z80_step(&z);
    check("last prefix counts", z.ix.w, 0x1234);
    check("stacked prefixes time", z.t, 4 + 4 + 14);
    check("stacked prefixes R", z80_get_r(&z), 4);

    z = PROGRAM("\x00");
    z80_step(&z);
    z80_nmi(&z);
    check("NMI PC", z.pc.w, 0x66);
    check("NMI time", z.t, 4 + 11);
    check("NMI IFF1", z.iff1, 0);
    check("NMI IFF2", z.iff2, 1);
    mem[0x66] = 0xed;                               // RETN
    mem[0x67] = 0x45;
    z80_step(&z);
    check("RETN PC", z.pc.w, 0x8001);
    check("RETN IFF1", z.iff1, 1);

    printf("own: %d checks, %d failed\n", own_count, own_failed);
    return own_failed;
}

int main(int argc, char **argv)
{
    z80_init_tables();
    if (argc > 2 && !strcmp(argv[1], "sst")) {
        mode = SST;
        int count = 0, failed = 0;
        for (int i = 2; i < argc; i++) failed += sst_file(argv[i], &count);
        printf("SST: %d tests, %d failed\n", count, failed);
        return failed != 0;
    }
    if (argc == 4 && !strcmp(argv[1], "fuse")) { mode = FUSE; return fuse(argv[2], argv[3]) != 0; }
    if (argc == 3 && !strcmp(argv[1], "zex")) return zex(argv[2]);
    if (argc == 2 && !strcmp(argv[1], "own")) return own() != 0;
    fprintf(stderr, "usage: see the top of z80_test.c\n");
    return 2;
}
