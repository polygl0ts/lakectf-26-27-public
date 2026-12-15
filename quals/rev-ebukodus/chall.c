// VM challenge. build: gcc -O2 -s -o chall chall.c   (runs ./vm_data; the VM program prints ./flag on success)
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// custom twister 
typedef struct { uint32_t s[624]; int i; } mt_t;

static void mt_seed(mt_t *m, uint32_t x) {
    m->s[0] = x;
    for (int i = 1; i < 624; i++) m->s[i] = 0x798E3A35u * (m->s[i - 1] ^ m->s[i - 1] >> 30) + i;
    m->i = 624;
}

static uint32_t mt_next(mt_t *m) {
    if (m->i == 624) {
        for (int i = 0; i < 624; i++) {
            uint32_t y = (m->s[i] & 0x80000000u) | (m->s[(i + 1) % 624] & 0x7FFFFFFFu);
            m->s[i] = m->s[(i + 397) % 624] ^ y >> 1 ^ (y & 1 ? 0xA428C44Au : 0);
        }
        m->i = 0;
    }
    uint32_t y = m->s[m->i++];
    y ^= y >> 11;
    y ^= y << 7 & 0x91C03700u;
    y ^= y << 15 & 0x57D60000u;
    return y ^ y >> 18;
}

static void mt_block(mt_t *m, uint8_t *o) {
    for (int j = 0; j < 64; j += 4) {
        uint32_t v = mt_next(m);
        o[j] = v, o[j + 1] = v >> 8, o[j + 2] = v >> 16, o[j + 3] = v >> 24;
    }
}

// machine state
#define CODE_MAX 0x1000
#define DATA_SIZE 0x800
#define STK_SIZE 0x200
#define EXT_SIZE 0x400

typedef struct { uint8_t op, a, b, c; uint16_t k; } op_t;  // mini-op and micro-op
typedef struct { uint8_t fmt; op_t m[7]; } insn_t;         // operand format + mini-op template

static uint8_t code[CODE_MAX], data[DATA_SIZE], stk[STK_SIZE], fz, fc, fn, run = 1;
static uint16_t R[16], ext[EXT_SIZE], ip, sp = STK_SIZE, D[4];  // D: decoded rd, rs, imm, length
static uint32_t L[8], lim[3] = {0, DATA_SIZE, STK_SIZE};       // L: hidden latches, lim[0] = code length
static uint8_t *const mem[3] = {code, data, stk};
static uint16_t *const sreg[2] = {&ip, &sp};
static op_t mbuf[8], ubuf[64];
static int mn, un, upc;

enum { RG_CODE, RG_DATA, RG_STK };
enum { S_IP, S_SP };
enum { A_ADD, A_SUB, A_AND, A_OR, A_XOR, A_NOT, A_SHL, A_SHR };
enum { C_Z, C_NZ, C_C, C_NC, C_N, C_NN };
enum { H_HALT, H_GETC, H_PUTC, H_SYS };
enum { U_RREG, U_WREG, U_IMM, U_ALU, U_MASK, U_FLAG, U_COND, U_UJMP, U_CHK, U_MRD, U_MWR, U_SGET, U_SSET, U_HOST };
enum { M_END, M_ADV, M_GETR, M_PUTR, M_LIT, M_OP, M_LDB, M_LDW, M_STB, M_STW, M_PUSH, M_POP, M_JREL, M_JCC, M_GETIP, M_SETIP, M_FLAG, M_HOST };
enum { F_N, F_R, F_RR, F_RI, F_RS, F_M, F_J, F_S };

static void die(void) { exit(1); }

static uint32_t a_add(uint32_t x, uint32_t y) { return x + y; }
static uint32_t a_sub(uint32_t x, uint32_t y) { return x - y; }
static uint32_t a_and(uint32_t x, uint32_t y) { return x & y; }
static uint32_t a_or(uint32_t x, uint32_t y) { return x | y; }
static uint32_t a_xor(uint32_t x, uint32_t y) { return x ^ y; }
static uint32_t a_not(uint32_t x, uint32_t y) { (void)y; return ~x & 0xFFFF; }
static uint32_t a_shl(uint32_t x, uint32_t y) { return x << (y & 15); }
static uint32_t a_shr(uint32_t x, uint32_t y) { return x >> (y & 15); }
static uint32_t (*const alu[])(uint32_t, uint32_t) = {a_add, a_sub, a_and, a_or, a_xor, a_not, a_shl, a_shr};

static uint32_t c_z(void) { return fz; }
static uint32_t c_nz(void) { return !fz; }
static uint32_t c_c(void) { return fc; }
static uint32_t c_nc(void) { return !fc; }
static uint32_t c_n(void) { return fn; }
static uint32_t c_nn(void) { return !fn; }
static uint32_t (*const cond[])(void) = {c_z, c_nz, c_c, c_nc, c_n, c_nn};

// syscalls
static void s_extrd(void) { if (R[1] >= EXT_SIZE) die(); R[0] = ext[R[1]]; }
static void s_extwr(void) { if (R[1] >= EXT_SIZE) die(); ext[R[1]] = R[2]; }
static void s_write(void) { if (R[1] + R[2] > DATA_SIZE) die(); R[0] = fwrite(data + R[1], 1, R[2], stdout); }
static void s_fread(void) {
    if (R[1] >= DATA_SIZE || !memchr(data + R[1], 0, DATA_SIZE - R[1]) || R[2] + R[3] > DATA_SIZE) die();
    FILE *f = fopen((char *)data + R[1], "rb");
    R[0] = f ? fread(data + R[2], 1, R[3], f) : 0;
    if (f) fclose(f);
}
static void (*const sys[])(void) = {s_extrd, s_extwr, s_write, s_fread};

static void h_halt(uint32_t *l) { (void)l; run = 0; }
static void h_getc(uint32_t *l) { fflush(stdout); int c = getchar(); *l = c == EOF ? 0xFFFF : c; }
static void h_putc(uint32_t *l) { putchar(*l & 0xFF); }
static void h_sys(uint32_t *l) { if (*l > 3) die(); sys[*l](); }
static void (*const host[])(uint32_t *) = {h_halt, h_getc, h_putc, h_sys};

static void u_rreg(const op_t *u) { L[u->a] = R[u->b]; }
static void u_wreg(const op_t *u) { R[u->b] = L[u->a]; }
static void u_imm(const op_t *u) { L[u->a] = u->k; }
static void u_alu(const op_t *u) { L[u->a] = alu[u->k](L[u->b], L[u->c]); }
static void u_mask(const op_t *u) { L[u->a] &= u->k; }
static void u_flag(const op_t *u) {
    if (u->k & 1) fz = !(L[u->a] & 0xFFFF);
    if (u->k & 2) fn = L[u->a] >> 15 & 1;
    if (u->k & 4) fc = L[u->a] >> 16 & 1;
}
static void u_cond(const op_t *u) { L[u->a] = cond[u->k](); }
static void u_ujmp(const op_t *u) { if (!L[u->a] == !u->b) upc += u->k; }
static void u_chk(const op_t *u) { if ((uint64_t)L[u->a] + u->k > lim[u->b]) die(); }
static void u_mrd(const op_t *u) { L[u->a] = mem[u->b][L[u->c]]; }
static void u_mwr(const op_t *u) { mem[u->b][L[u->c]] = L[u->a]; }
static void u_sget(const op_t *u) { L[u->a] = *sreg[u->b]; }
static void u_sset(const op_t *u) { *sreg[u->b] = L[u->a]; }
static void u_host(const op_t *u) { host[u->k](&L[u->a]); }
static void (*const utab[])(const op_t *) = {u_rreg, u_wreg, u_imm, u_alu, u_mask, u_flag, u_cond, u_ujmp, u_chk, u_mrd, u_mwr, u_sget, u_sset, u_host};

static void emit(int op, int a, int b, int c, int k) {
    if (un == 64) die();
    ubuf[un++] = (op_t){op, a, b, c, k};
}
static void m_adv(const op_t *m) {
    emit(U_SGET, 7, S_IP, 0, 0); emit(U_IMM, 6, 0, 0, m->k); emit(U_ALU, 7, 7, 6, A_ADD);
    emit(U_MASK, 7, 0, 0, 0xFFFF); emit(U_CHK, 7, RG_CODE, 0, 0); emit(U_SSET, 7, S_IP, 0, 0);
}
static void m_getr(const op_t *m) { emit(U_IMM, m->a, 0, 0, 0); emit(U_RREG, m->a, m->b, 0, 0); emit(U_MASK, m->a, 0, 0, 0xFFFF); }
static void m_putr(const op_t *m) { emit(U_MASK, m->a, 0, 0, 0xFFFF); emit(U_WREG, m->a, m->b, 0, 0); }
static void m_lit(const op_t *m) { emit(U_IMM, m->a, 0, 0, m->k); emit(U_MASK, m->a, 0, 0, 0xFFFF); }
static void m_op(const op_t *m) {  // k = alu op | flag mask << 4
    emit(U_ALU, m->a, m->b, m->c, m->k & 15);
    if (m->k >> 4) emit(U_FLAG, m->a, 0, 0, m->k >> 4);
    emit(U_MASK, m->a, 0, 0, 0xFFFF);
}
// memory
static void m_ldb(const op_t *m) { emit(U_CHK, m->b, m->c, 0, 1); emit(U_MRD, m->a, m->c, m->b, 0); emit(U_MASK, m->a, 0, 0, 0xFF); }
static void m_ldw(const op_t *m) {
    emit(U_CHK, m->b, m->c, 0, 2); emit(U_MRD, m->a, m->c, m->b, 0);
    emit(U_IMM, 5, 0, 0, 1); emit(U_ALU, 4, m->b, 5, A_ADD); emit(U_MRD, 4, m->c, 4, 0);
    emit(U_IMM, 5, 0, 0, 8); emit(U_ALU, 4, 4, 5, A_SHL); emit(U_ALU, m->a, m->a, 4, A_OR); emit(U_MASK, m->a, 0, 0, 0xFFFF);
}
static void m_stb(const op_t *m) { emit(U_CHK, m->b, m->c, 0, 1); emit(U_MWR, m->a, m->c, m->b, 0); }
static void m_stw(const op_t *m) {
    emit(U_CHK, m->b, m->c, 0, 2); emit(U_MWR, m->a, m->c, m->b, 0);
    emit(U_IMM, 5, 0, 0, 1); emit(U_ALU, 4, m->b, 5, A_ADD);
    emit(U_IMM, 5, 0, 0, 8); emit(U_ALU, 5, m->a, 5, A_SHR); emit(U_MWR, 5, m->c, 4, 0);
}
static void m_push(const op_t *m) {
    emit(U_SGET, 3, S_SP, 0, 0); emit(U_IMM, 5, 0, 0, 2); emit(U_ALU, 3, 3, 5, A_SUB); emit(U_MASK, 3, 0, 0, 0xFFFF);
    m_stw(&(op_t){M_STW, m->a, 3, RG_STK, 0});
    emit(U_SSET, 3, S_SP, 0, 0);
}
static void m_pop(const op_t *m) {
    emit(U_SGET, 3, S_SP, 0, 0);
    m_ldw(&(op_t){M_LDW, m->a, 3, RG_STK, 0});
    emit(U_IMM, 5, 0, 0, 2); emit(U_ALU, 3, 3, 5, A_ADD); emit(U_MASK, 3, 0, 0, 0xFFFF); emit(U_SSET, 3, S_SP, 0, 0);
}
static void m_jrel(const op_t *m) {
    emit(U_SGET, 7, S_IP, 0, 0); emit(U_IMM, 6, 0, 0, m->k); emit(U_ALU, 7, 7, 6, A_ADD);
    emit(U_MASK, 7, 0, 0, 0xFFFF); emit(U_CHK, 7, RG_CODE, 0, 1); emit(U_SSET, 7, S_IP, 0, 0);
}
static void m_jcc(const op_t *m) {  // a = condition: skip the jump body when it is false
    emit(U_COND, 5, 0, 0, m->a);
    int at = un;
    emit(U_UJMP, 5, 0, 0, 0);
    m_jrel(m);
    ubuf[at].k = un - at - 1;
}
static void m_getip(const op_t *m) { emit(U_SGET, m->a, S_IP, 0, 0); }
static void m_setip(const op_t *m) { emit(U_CHK, m->a, RG_CODE, 0, 1); emit(U_SSET, m->a, S_IP, 0, 0); }
static void m_flag(const op_t *m) { emit(U_FLAG, m->a, 0, 0, m->k); }
static void m_host(const op_t *m) { emit(U_HOST, m->a, 0, 0, m->k); }
static void (*const mtab[])(const op_t *) = {0, m_adv, m_getr, m_putr, m_lit, m_op, m_ldb, m_ldw, m_stb, m_stw, m_push, m_pop, m_jrel, m_jcc, m_getip, m_setip, m_flag, m_host};

// ---- level 1: instruction decode -> mini-ops ----
static uint8_t fetch(unsigned i) { if (ip + i >= lim[0]) die(); return code[ip + i]; }
static void f_n(void) { D[3] = 1; }
static void f_r(void) { if ((D[0] = fetch(1)) > 15) die(); D[3] = 2; }
static void f_rr(void) { D[0] = fetch(1) >> 4; D[1] = fetch(1) & 15; D[3] = 2; }
static void f_ri(void) { if ((D[0] = fetch(1)) > 15) die(); D[2] = fetch(2) | fetch(3) << 8; D[3] = 4; }
static void f_rs(void) { if ((D[0] = fetch(1)) > 15 || (D[2] = fetch(2)) > 15) die(); D[3] = 3; }
static void f_m(void) { D[0] = fetch(1) >> 4; D[1] = fetch(1) & 15; D[2] = fetch(2) | fetch(3) << 8; D[3] = 4; }
static void f_j(void) { D[2] = fetch(1) | fetch(2) << 8; D[3] = 3; }
static void f_s(void) { if ((D[2] = fetch(1)) > 3) die(); D[3] = 2; }
static void (*const ftab[])(void) = {f_n, f_r, f_rr, f_ri, f_rs, f_m, f_j, f_s};

// template operand refs: b >= 0xF0 and k >= 0xFFF0 index D[]
#define RD 0xF0
#define RS 0xF1
#define IM 0xFFF2
#define LN 0xFFF3
#define ZN 3
#define ZNC 7
#define ADV {M_ADV, 0, 0, 0, LN}
#define GET(l, r) {M_GETR, l, r, 0, 0}
#define PUT(l, r) {M_PUTR, l, r, 0, 0}
#define LIT(l, v) {M_LIT, l, 0, 0, v}
#define OP(d, x, y, f, fl) {M_OP, d, x, y, (f) | (fl) << 4}
#define MO(o, l, v) {o, l, 0, 0, v}
#define RR(f) {F_RR, {ADV, GET(0, RD), GET(1, RS), OP(0, 0, 1, f, ZNC), PUT(0, RD)}}
#define RI(f) {F_RI, {ADV, GET(0, RD), LIT(1, IM), OP(0, 0, 1, f, ZNC), PUT(0, RD)}}
#define SH(f) {F_RR, {ADV, GET(0, RD), GET(1, RS), LIT(2, 15), OP(1, 1, 2, A_AND, 0), OP(0, 0, 1, f, ZNC), PUT(0, RD)}}
#define SHI(f) {F_RS, {ADV, GET(0, RD), LIT(1, IM), OP(0, 0, 1, f, ZNC), PUT(0, RD)}}
#define LD(w) {F_M, {ADV, GET(0, RS), LIT(1, IM), OP(0, 0, 1, A_ADD, 0), {w, 2, 0, RG_DATA, 0}, MO(M_FLAG, 2, ZN), PUT(2, RD)}}
#define ST(w) {F_M, {ADV, GET(0, RS), LIT(1, IM), OP(0, 0, 1, A_ADD, 0), GET(2, RD), {w, 2, 0, RG_DATA, 0}}}
#define JCC(c) {F_J, {ADV, MO(M_JCC, c, IM)}}

static const insn_t itab[256] = {
    [0x13] = {F_N, {ADV}},                                                          // nop
    [0x60] = {F_N, {ADV, MO(M_HOST, 0, H_HALT)}},                                   // halt
    [0xD6] = {F_N, {ADV, MO(M_POP, 0, 0), MO(M_SETIP, 0, 0)}},                      // ret
    [0x38] = {F_RR, {ADV, GET(0, RS), PUT(0, RD)}},                                 // mov
    [0xF3] = RR(A_ADD), [0xAC] = RR(A_SUB), [0x86] = RR(A_AND), [0x5D] = RR(A_OR), [0xE3] = RR(A_XOR),
    [0xED] = SH(A_SHL), [0x62] = SH(A_SHR),
    [0x51] = {F_RR, {ADV, GET(0, RD), GET(1, RS), OP(0, 0, 1, A_SUB, ZNC)}},       // cmp
    [0x80] = {F_R, {ADV, GET(0, RD), OP(0, 0, 0, A_NOT, ZNC), PUT(0, RD)}},        // not
    [0xDE] = {F_R, {ADV, GET(0, RD), MO(M_PUSH, 0, 0)}},                           // push
    [0x3B] = {F_R, {ADV, MO(M_POP, 0, 0), PUT(0, RD)}},                            // pop
    [0x5C] = {F_R, {ADV, MO(M_HOST, 0, H_GETC), PUT(0, RD)}},                      // read
    [0xC2] = {F_R, {ADV, GET(0, RD), MO(M_HOST, 0, H_PUTC)}},                      // write
    [0x22] = {F_RI, {ADV, LIT(0, IM), PUT(0, RD)}},                                // movi
    [0xC1] = RI(A_ADD), [0xEF] = RI(A_SUB), [0x05] = RI(A_AND), [0xC0] = RI(A_OR), [0xE1] = RI(A_XOR),
    [0x36] = {F_RI, {ADV, GET(0, RD), LIT(1, IM), OP(0, 0, 1, A_SUB, ZNC)}},       // cmpi
    [0x83] = SHI(A_SHL), [0xDD] = SHI(A_SHR),
    [0x34] = LD(M_LDB), [0x49] = LD(M_LDW), [0xAD] = ST(M_STB), [0x2B] = ST(M_STW),
    [0xF6] = {F_J, {ADV, MO(M_JREL, 0, IM)}},                                      // jmp
    [0x14] = JCC(C_Z), [0x1D] = JCC(C_NZ), [0x8B] = JCC(C_C), [0xB2] = JCC(C_NC), [0xCB] = JCC(C_N), [0x7E] = JCC(C_NN),
    [0x07] = {F_J, {ADV, MO(M_GETIP, 0, 0), MO(M_PUSH, 0, 0), MO(M_JREL, 0, IM)}}, // call
    [0xC6] = {F_S, {ADV, LIT(0, IM), MO(M_HOST, 0, H_SYS)}},                       // sys
};

static void step(void) {
    const insn_t *in = &itab[fetch(0)];
    if (!in->m[0].op) die();
    ftab[in->fmt]();
    mn = un = 0;
    for (int i = 0; i < 7 && in->m[i].op; i++) {
        op_t m = in->m[i];
        if (m.b >= 0xF0) m.b = D[m.b - 0xF0];
        if (m.k >= 0xFFF0) m.k = D[m.k - 0xFFF0];
        mbuf[mn++] = m;
    }
    // mini-ops -> micro-ops
    for (int i = 0; i < mn; i++) mtab[mbuf[i].op](&mbuf[i]);
    // micro-op execution
    for (upc = 0; upc < un;) {
        const op_t *u = &ubuf[upc++];
        utab[u->op](u);
    }
}

int main(void) {
    static uint8_t img[0x4000];
    FILE *f = fopen("vm_data", "rb");
    if (!f) return 1;
    size_t n = fread(img, 1, sizeof img, f);
    fclose(f);
    if (!n || n % 64) return 1;

    // pages: per-page twister seeded from the master stream; unshuffle, unmix, unchain
    mt_t g, k;
    uint8_t prev[64], key[64], perm[64], ct[64];
    mt_seed(&g, 0x2CF50A29u);
    mt_block(&g, prev);
    for (size_t p = 0; p < n; p += 64) {
        uint8_t *c = img + p;
        mt_seed(&k, mt_next(&g));
        mt_block(&k, key);
        for (int j = 0; j < 64; j++) perm[j] = j;
        for (int j = 63; j > 0; j--) {
            int r = mt_next(&k) % (j + 1);
            uint8_t t = perm[j]; perm[j] = perm[r]; perm[r] = t;
        }
        memcpy(ct, c, 64);
        for (int j = 0; j < 64; j++) {
            uint8_t v = ct[perm[j]] ^ key[(j * 7 + 3) & 63], r = key[j] >> 3 & 7;
            c[j] = (uint8_t)((uint8_t)(v >> r | v << (8 - r)) - key[j]) ^ prev[j];
        }
        memcpy(prev, ct, 64);
    }

    // image: u16 code length, u16 data length, code, data
    lim[0] = img[0] | img[1] << 8;
    uint32_t dl = img[2] | img[3] << 8;
    if (lim[0] > CODE_MAX || dl > DATA_SIZE || 4 + lim[0] + dl > n) return 1;
    memcpy(code, img + 4, lim[0]);
    memcpy(data, img + 4 + lim[0], dl);
    while (run) step();
    return 0;
}
