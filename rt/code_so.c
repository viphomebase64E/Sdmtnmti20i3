/* Loads tmnt_code.so (the translated game code the user made from their TMNT_EN.EXE) into executable memory and links it to
 * the runtime. Vita: a 32-bit ARM module in a VM domain. Elsewhere (the Android build): a 64-bit AArch64 module copied into
 * anonymous memory (apps may not execute files from their own folders, so the file is never mapped as code). */
#ifdef TMNT_CODE_SO
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#ifdef __vita__
#include <psp2/kernel/sysmem.h>
#else
#include <sys/mman.h>
#include <unistd.h>
#endif

#include "code_so.h"
#include "game_hooks.h"
#include "plat.h"
#include "runtime.h"

#ifdef __vita__
#define VM_BLOCK_MAX (16U << 20)   /* the system limit for one executable block */
#endif

const tmnt_code_exports *tmnt_code_mod;

/* Helpers the compiler may call, declared only to take their address. ARM32 (Vita): the ARM EABI helpers of libgcc and
 * newlib. AArch64 (Android): what clang emits for 128-bit operations out of the translated code's 64-bit maths. */
#if defined(__aarch64__) || defined(__x86_64__)
#define EABI_HELPERS(X) \
    X(__multi3) X(__divti3) X(__udivti3) X(__modti3) X(__umodti3) \
    X(__ashlti3) X(__ashrti3) X(__lshrti3)
#else
#define EABI_HELPERS(X) \
    X(__aeabi_idiv) X(__aeabi_uidiv) X(__aeabi_idivmod) X(__aeabi_uidivmod) X(__aeabi_ldivmod) X(__aeabi_uldivmod) \
    X(__aeabi_d2lz) X(__aeabi_d2ulz) X(__aeabi_f2lz) X(__aeabi_f2ulz) X(__aeabi_l2d) X(__aeabi_ul2d) X(__aeabi_l2f) X(__aeabi_ul2f) \
    X(__aeabi_llsl) X(__aeabi_llsr) X(__aeabi_lasr) X(__aeabi_lcmp) X(__aeabi_ulcmp) \
    X(__aeabi_memcpy) X(__aeabi_memcpy4) X(__aeabi_memcpy8) X(__aeabi_memmove) X(__aeabi_memmove4) X(__aeabi_memmove8) \
    X(__aeabi_memset) X(__aeabi_memset4) X(__aeabi_memset8) X(__aeabi_memclr) X(__aeabi_memclr4) X(__aeabi_memclr8) \
    X(__popcountsi2) X(__paritysi2) X(__clzdi2) X(__ctzdi2)
#endif
#define EABI_DECL(name) extern void name(void);
EABI_HELPERS(EABI_DECL)
#undef EABI_DECL

/* Everything else the translated code may import: libc, libm and the runtime (guest.h, game_hooks.h). */
#define CODE_IMPORTS(X) \
    X(memcpy) X(memmove) X(memset) X(memcmp) X(strlen) X(wcslen) \
    X(sin) X(cos) X(tan) X(atan) X(atan2) X(sqrt) X(fabs) X(trunc) X(floor) X(ceil) X(round) X(rint) X(nearbyint) X(remainder) \
    X(fmod) X(ldexp) X(frexp) X(log) X(log2) X(log10) X(exp) X(exp2) X(pow) \
    X(sinf) X(cosf) X(atan2f) X(sqrtf) X(fabsf) X(truncf) X(floorf) X(ceilf) X(roundf) X(fmodf) \
    X(guest_membase) X(guest_trace_on) X(guest_call) X(guest_cpuid) X(guest_fault) X(guest_fs_base) X(guest_int3) X(guest_rdtsc) \
    X(guest_trace_enter) X(guest_prof_cpu) X(guest_prof_fn) X(guest_pt_cpu) X(guest_pt_shift) \
    X(tmnt_fast_anim_curve) X(tmnt_fast_frame) X(tmnt_fast_task_create) X(tmnt_fast_stage_screen) X(tmnt_fast_draw_tasks_a) X(tmnt_fast_draw_tasks_b) X(tmnt_fast_list_insert) \
    X(tmnt_fast_list_remove) X(tmnt_fast_list_slot) X(tmnt_fast_task_free) X(tmnt_fast_task_destroy) X(tmnt_fast_getptd) X(tmnt_fast_hanim_attach) X(tmnt_fast_rw_flush_states) X(tmnt_fast_rw_invsqrt) \
    X(tmnt_fast_rw_matrix_multiply) X(tmnt_fast_rw_v3d_length) X(tmnt_fast_rw_xform_point) X(tmnt_fast_rw_xform_points) \
    X(tmnt_fast_sfd_skip) X(tmnt_fast_sfd_yuv_argb) X(tmnt_fast_skin1) X(tmnt_fast_skin2) X(tmnt_fast_skin4) X(tmnt_fast_sphere_tri) \
    X(tmnt_fast_ticks) X(tmnt_fast_toon_ink_quad) X(tmnt_fast_toon_ink_vertex) \
    X(tmnt_hook_draw) X(tmnt_hook_logic) X(tmnt_hook_pad_settings) X(tmnt_hook_present) X(tmnt_hook_set_next_area) X(tmnt_hook_open_resource) \
    X(tmnt_hook_sfd_frame) X(tmnt_hook_skip_check) X(tmnt_hook_start_area) X(tmnt_hook_title) \
    X(tmnt_region_pad_label) X(tmnt_region_pad_label_check) X(tmnt_region_toon_cam_vectors) X(tmnt_region_toon_cam_vectors_check) \
    X(tmnt_region_toon_copy_nrm) X(tmnt_region_toon_copy_nrm_check) X(tmnt_region_toon_copy_pos) X(tmnt_region_toon_copy_pos_check) \
    X(tmnt_region_toon_edges) X(tmnt_region_toon_edges_check) X(tmnt_region_toon_face_normals) \
    X(tmnt_region_toon_face_normals_check) X(tmnt_region_toon_facing) X(tmnt_region_toon_facing_check)

/* Declared by guest.h only in the exact-profile build; the runtime always defines them. */
extern struct CPU *guest_prof_cpu;
extern volatile uint32_t guest_prof_fn;

typedef struct { const char *name; const void *addr; } code_import;
#define IMPORT_ENTRY(name) { #name, (const void *)&name },
static const code_import imports[] = { EABI_HELPERS(IMPORT_ENTRY) CODE_IMPORTS(IMPORT_ENTRY) };
#undef IMPORT_ENTRY

/* The runtime's calls into the translated code go through the module's table. */
#define CODE_TRAMPOLINE(name) void name(CPU *__restrict c) { tmnt_code_mod->name(c); }
TMNT_CODE_DIRECT(CODE_TRAMPOLINE)
#undef CODE_TRAMPOLINE

static void fail(const char *fmt, ...)
{
    char msg[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    rt_log("[code] fatal: %s\n", msg);
    plat_fatal(msg);
}

static const void *find_import(const char *name)
{
    for (size_t i = 0; i < sizeof imports / sizeof imports[0]; i++)
        if (strcmp(imports[i].name, name) == 0) return imports[i].addr;
    return NULL;
}

#ifdef __vita__

enum { PT_LOAD = 1, PT_DYNAMIC = 2 };
enum { DT_NULL = 0, DT_PLTRELSZ = 2, DT_STRTAB = 5, DT_SYMTAB = 6, DT_RELA = 7, DT_REL = 17, DT_RELSZ = 18, DT_JMPREL = 23, DT_RELR = 36 };
enum { R_ARM_ABS32 = 2, R_ARM_GLOB_DAT = 21, R_ARM_JUMP_SLOT = 22, R_ARM_RELATIVE = 23 };

typedef struct { uint8_t ident[16]; uint16_t type, machine; uint32_t version, entry, phoff, shoff, flags; uint16_t ehsize, phentsize, phnum, shentsize, shnum, shstrndx; } elf_ehdr;
typedef struct { uint32_t type, offset, vaddr, paddr, filesz, memsz, flags, align; } elf_phdr;
typedef struct { uint32_t name, value, size; uint8_t info, other; uint16_t shndx; } elf_sym;
typedef struct { int32_t tag; uint32_t val; } elf_dyn;
typedef struct { uint32_t offset, info; } elf_rel;

static int vm_open;

static void relocate(uint8_t *base, uint32_t span, const elf_rel *rel, uint32_t bytes, const elf_sym *syms, const char *strs)
{
    for (uint32_t i = 0; i < bytes / sizeof *rel; i++) {
        uint32_t type = rel[i].info & 0xff, s = rel[i].info >> 8;
        if (rel[i].offset > span - 4) fail("tmnt_code.so is damaged (relocation outside the module).\n\nMake it again on your computer.");
        uint32_t *where = (uint32_t *)(base + rel[i].offset), value = 0;
        if (type != R_ARM_RELATIVE) {
            const elf_sym *sym = &syms[s];
            if (sym->shndx) {
                value = (uint32_t)base + sym->value;
            } else {
                const void *p = find_import(strs + sym->name);
                if (!p)
                    fail("tmnt_code.so needs \"%s\", which this version of the port does not provide.\n\n"
                         "Make tmnt_code.so with the tools of the same release as the VPK.", strs + sym->name);
                value = (uint32_t)p;
            }
        }
        switch (type) {
        case R_ARM_RELATIVE: *where += (uint32_t)base; break;
        case R_ARM_ABS32: *where += value; break;
        case R_ARM_GLOB_DAT:
        case R_ARM_JUMP_SLOT: *where = value; break;
        default: fail("tmnt_code.so uses relocation type %u, which the loader does not handle.\n\nMake it with the tools of the same release as the VPK.", type);
        }
    }
}

const tmnt_code_exports *code_so_load(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        fail("The game code (tmnt_code.so) is missing from ux0:data/TMNT2003/.\n\n"
             "Make it on your computer from your copy of the game with tools/make_vita_files.py (see the README), then copy it there.");
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *file = size > (long)sizeof(elf_ehdr) ? malloc((size_t)size) : NULL;
    int ok = file && fread(file, 1, (size_t)size, f) == (size_t)size;
    fclose(f);
    const elf_ehdr *eh = (const elf_ehdr *)file;
    if (!ok || memcmp(eh->ident, "\x7f" "ELF\x01\x01", 6) != 0 || eh->type != 3 || eh->machine != 40 ||
        eh->phoff + (uint32_t)eh->phnum * sizeof(elf_phdr) > (uint32_t)size)
        fail("tmnt_code.so is not a Vita game module (or could not be read).\n\nMake it again on your computer.");

    const elf_phdr *ph = (const elf_phdr *)(file + eh->phoff);
    uint32_t span = 0, dyn = 0;
    for (int i = 0; i < eh->phnum; i++) {
        if (ph[i].type == PT_LOAD) {
            if (ph[i].offset + ph[i].filesz > (uint32_t)size || ph[i].filesz > ph[i].memsz) fail("tmnt_code.so is damaged.\n\nMake it again on your computer.");
            if (ph[i].vaddr + ph[i].memsz > span) span = ph[i].vaddr + ph[i].memsz;
        } else if (ph[i].type == PT_DYNAMIC) {
            dyn = ph[i].vaddr;
        }
    }
    uint32_t block = (span + 0xfffffU) & ~0xfffffU;
    if (!dyn || !span || block > VM_BLOCK_MAX) fail("tmnt_code.so has an unexpected layout (%u KB).\n\nMake it with the tools of the same release as the VPK.", span >> 10);

    SceUID uid = sceKernelAllocMemBlockForVM("tmnt_code", block);
    uint8_t *base = NULL;
    if (uid < 0 || sceKernelGetMemBlockBase(uid, (void **)&base) < 0) fail("Not enough memory for the game code (error %08x).", (unsigned)uid);

    sceKernelOpenVMDomain();
    vm_open = 1;
    memset(base, 0, block);
    for (int i = 0; i < eh->phnum; i++)
        if (ph[i].type == PT_LOAD) memcpy(base + ph[i].vaddr, file + ph[i].offset, ph[i].filesz);
    uint32_t rel = 0, relsz = 0, jmprel = 0, pltrelsz = 0, symtab = 0, strtab = 0;
    for (const elf_dyn *d = (const elf_dyn *)(base + dyn); d->tag != DT_NULL; d++) {
        switch (d->tag) {
        case DT_REL: rel = d->val; break;
        case DT_RELSZ: relsz = d->val; break;
        case DT_JMPREL: jmprel = d->val; break;
        case DT_PLTRELSZ: pltrelsz = d->val; break;
        case DT_SYMTAB: symtab = d->val; break;
        case DT_STRTAB: strtab = d->val; break;
        case DT_RELA:
        case DT_RELR: fail("tmnt_code.so uses a relocation format the loader does not handle.\n\nMake it with the tools of the same release as the VPK."); break;
        }
    }
    const elf_sym *syms = (const elf_sym *)(base + symtab);
    const char *strs = (const char *)(base + strtab);
    if (rel) relocate(base, span, (const elf_rel *)(base + rel), relsz, syms, strs);
    if (jmprel) relocate(base, span, (const elf_rel *)(base + jmprel), pltrelsz, syms, strs);
    sceKernelCloseVMDomain();
    vm_open = 0;
    sceKernelSyncVMDomain(uid, base, block);

    const tmnt_code_exports *x = (const tmnt_code_exports *)(base + eh->entry);
    if (eh->entry > span - sizeof *x || x->magic != TMNT_CODE_MAGIC || x->version != TMNT_CODE_VERSION)
        fail("tmnt_code.so does not match this version of the port.\n\nMake it with the tools of the same release as the VPK.");
    free(file);
    rt_log("[code] %s: %u KB at %p, %u relocations, %u functions\n", path, span >> 10, (void *)base, (relsz + pltrelsz) / 8,
           *x->func_count);
    tmnt_code_mod = x;
    return x;
}

#else /* !__vita__: the Android build (and the loader's host self-test) */

enum { PT_LOAD = 1, PT_DYNAMIC = 2 };
enum { DT_NULL = 0, DT_PLTRELSZ = 2, DT_PLTREL = 20, DT_STRTAB = 5, DT_SYMTAB = 6, DT_RELA = 7, DT_RELASZ = 8, DT_RELAENT = 9,
       DT_REL = 17, DT_RELSZ = 18, DT_JMPREL = 23, DT_RELRSZ = 35, DT_RELR = 36, DT_RELRENT = 37 };
enum { PF_X = 1, PF_W = 2 };
#if defined(__x86_64__)
/* x86-64 relocations: the same loader logic, exercised by the host self-test against a locally built module. */
enum { R_ABS64 = 1, R_GLOB_DAT = 6, R_JUMP_SLOT = 7, R_RELATIVE = 8 };
#define EM_EXPECTED 62    /* EM_X86_64 */
#else
/* AArch64 relocations (the Android build). */
enum { R_ABS64 = 257, R_GLOB_DAT = 1025, R_JUMP_SLOT = 1026, R_RELATIVE = 1027 };
#define EM_EXPECTED 183   /* EM_AARCH64 */
#endif

typedef struct { uint8_t ident[16]; uint16_t type, machine; uint32_t version; uint64_t entry, phoff, shoff; uint32_t flags; uint16_t ehsize, phentsize, phnum, shentsize, shnum, shstrndx; } elf64_ehdr;
typedef struct { uint32_t type, flags; uint64_t offset, vaddr, paddr, filesz, memsz, align; } elf64_phdr;
typedef struct { uint32_t name; uint8_t info, other; uint16_t shndx; uint64_t value, size; } elf64_sym;
typedef struct { int64_t tag; uint64_t val; } elf64_dyn;
typedef struct { uint64_t offset, info; int64_t addend; } elf64_rela;
typedef struct { uint64_t offset, info; } elf64_rel;

static uint64_t sym_value(uint8_t *base, uint64_t span, const elf64_sym *sym, const char *strs)
{
    if (sym->shndx) {
        if (sym->value >= span) fail("tmnt_code.so is damaged (symbol outside the module).\n\nMake it again on your computer.");
        return (uint64_t)(uintptr_t)(base + sym->value);
    }
    const void *p = find_import(strs + sym->name);
    if (!p)
        fail("tmnt_code.so needs \"%s\", which this version of the port does not provide.\n\n"
             "Make tmnt_code.so again with tools/make_android_files.py of this same version.", strs + sym->name);
    return (uint64_t)(uintptr_t)p;
}

static void relocate64(uint8_t *base, uint64_t span, const elf64_rela *rel, uint64_t bytes, const elf64_sym *syms, const char *strs)
{
    for (uint64_t i = 0; i < bytes / sizeof *rel; i++) {
        uint32_t type = (uint32_t)(rel[i].info & 0xffffffffu);
        uint32_t s = (uint32_t)(rel[i].info >> 32);
        if (rel[i].offset > span - 8) fail("tmnt_code.so is damaged (relocation outside the module).\n\nMake it again on your computer.");
        uint64_t *where = (uint64_t *)(base + rel[i].offset);
        switch (type) {
        case R_RELATIVE: *where = (uint64_t)(uintptr_t)base + (uint64_t)rel[i].addend; break;
        case R_ABS64: *where = sym_value(base, span, &syms[s], strs) + (uint64_t)rel[i].addend; break;
        case R_GLOB_DAT:
        case R_JUMP_SLOT: *where = sym_value(base, span, &syms[s], strs); break;
        default: fail("tmnt_code.so uses relocation type %u, which the loader does not handle.\n\nMake it again with tools/make_android_files.py.", type);
        }
    }
}

/* DT_RELR relative relocations: even entries are offsets of one word each, odd entries are bitmaps of the words after the
 * cursor (gABI). The word holds the addend, so it becomes addend + base. */
static void relocate_relr(uint8_t *base, uint64_t span, const uint64_t *relr, uint64_t bytes)
{
    uint64_t cursor = 0;
    for (uint64_t i = 0; i < bytes / sizeof *relr; i++) {
        uint64_t r = relr[i];
        if ((r & 1) == 0) {
            if (r > span - 8) fail("tmnt_code.so is damaged (relocation outside the module).\n\nMake it again on your computer.");
            cursor = r + 8;
            *(uint64_t *)(base + r) += (uint64_t)(uintptr_t)base;
        } else {
            for (int b = 1; b < 64; b++)
                if (r & (1ULL << b)) {
                    uint64_t off = cursor + (uint64_t)(b - 1) * 8;
                    if (off > span - 8) fail("tmnt_code.so is damaged (relocation outside the module).\n\nMake it again on your computer.");
                    *(uint64_t *)(base + off) += (uint64_t)(uintptr_t)base;
                }
            cursor += 63 * 8;
        }
    }
}

const tmnt_code_exports *code_so_load(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        fail("The game code (tmnt_code.so) is missing from the game folder.\n\n"
             "Make it on your computer from your copy of the game with tools/make_android_files.py (see the README), then copy it there.");
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *file = size > (long)sizeof(elf64_ehdr) ? malloc((size_t)size) : NULL;
    int ok = file && fread(file, 1, (size_t)size, f) == (size_t)size;
    fclose(f);
    const elf64_ehdr *eh = (const elf64_ehdr *)file;
    if (!ok || memcmp(eh->ident, "\x7f" "ELF\x02\x01", 6) != 0 || eh->type != 3 || eh->machine != EM_EXPECTED ||
        eh->phoff + (uint64_t)eh->phnum * sizeof(elf64_phdr) > (uint64_t)size)
        fail("tmnt_code.so is not an AArch64 game module (or could not be read).\n\nMake it again with tools/make_android_files.py.");

    const elf64_phdr *ph = (const elf64_phdr *)(file + eh->phoff);
    uint64_t span = 0, dyn = 0;
    for (int i = 0; i < eh->phnum; i++) {
        if (ph[i].type == PT_LOAD) {
            if (ph[i].offset + ph[i].filesz > (uint64_t)size || ph[i].filesz > ph[i].memsz) fail("tmnt_code.so is damaged.\n\nMake it again on your computer.");
            if (ph[i].vaddr + ph[i].memsz > span) span = ph[i].vaddr + ph[i].memsz;
        } else if (ph[i].type == PT_DYNAMIC) {
            dyn = ph[i].vaddr;
        }
    }
    long page = sysconf(_SC_PAGESIZE);
    uint64_t block = (span + (uint64_t)page - 1) & ~((uint64_t)page - 1);
    if (!dyn || !span || block > (512U << 20)) fail("tmnt_code.so has an unexpected layout (%u KB).\n\nMake it again with tools/make_android_files.py.", (unsigned)(span >> 10));

    uint8_t *base = mmap(NULL, (size_t)block, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (base == MAP_FAILED) fail("Not enough memory for the game code (%u MB).", (unsigned)(block >> 20));

    memset(base, 0, (size_t)block);
    for (int i = 0; i < eh->phnum; i++)
        if (ph[i].type == PT_LOAD) memcpy(base + ph[i].vaddr, file + ph[i].offset, (size_t)ph[i].filesz);
    uint64_t rela = 0, relasz = 0, jmprel = 0, pltrelsz = 0, pltrel = 0, symtab = 0, strtab = 0, relr = 0, relrsz = 0;
    for (const elf64_dyn *d = (const elf64_dyn *)(base + dyn); d->tag != DT_NULL; d++) {
        switch (d->tag) {
        case DT_RELA: rela = d->val; break;
        case DT_RELASZ: relasz = d->val; break;
        case DT_JMPREL: jmprel = d->val; break;
        case DT_PLTRELSZ: pltrelsz = d->val; break;
        case DT_PLTREL: pltrel = d->val; break;
        case DT_SYMTAB: symtab = d->val; break;
        case DT_STRTAB: strtab = d->val; break;
        case DT_RELR: relr = d->val; break;
        case DT_RELRSZ: relrsz = d->val; break;
        case DT_REL:
        case DT_RELSZ: fail("tmnt_code.so uses REL relocations; make it again with tools/make_android_files.py."); break;
        }
    }
    const elf64_sym *syms = (const elf64_sym *)(base + symtab);
    const char *strs = (const char *)(base + strtab);
    if (rela) relocate64(base, span, (const elf64_rela *)(base + rela), relasz, syms, strs);
    if (relr) relocate_relr(base, span, (const uint64_t *)(base + relr), relrsz);
    if (jmprel) {
        if (pltrel != DT_RELA)
            fail("tmnt_code.so uses PLT relocations the loader does not handle.\n\nMake it again with tools/make_android_files.py.");
        relocate64(base, span, (const elf64_rela *)(base + jmprel), pltrelsz, syms, strs);
    }

    /* Final page permissions like a dynamic linker's: code RX, data RW, pages shared between the two stay RWX. */
    uint8_t *perm = calloc(1, (size_t)(block / (uint64_t)page + 2));
    if (perm) {
        for (int i = 0; i < eh->phnum; i++) {
            if (ph[i].type != PT_LOAD || !ph[i].memsz) continue;
            int bits = ((ph[i].flags & PF_X) ? 4 : 0) | ((ph[i].flags & PF_W) ? 2 : 0) | 1;
            for (uint64_t p = ph[i].vaddr & ~((uint64_t)page - 1); p < ph[i].vaddr + ph[i].memsz; p += (uint64_t)page)
                perm[p / (uint64_t)page] |= (uint8_t)bits;
        }
        for (uint64_t p = 0, run = 0; p <= block / (uint64_t)page; p++) {
            uint8_t bits = p < block / (uint64_t)page ? perm[p] : 0;
            if (p == 0 || bits != perm[run]) {
                if (p > run)
                    mprotect(base + run * (uint64_t)page, (size_t)((p - run) * (uint64_t)page),
                             (perm[run] & 4 ? PROT_EXEC : 0) | (perm[run] & 2 ? PROT_WRITE : 0) | (perm[run] & 1 ? PROT_READ : 0));
                run = p;
            }
        }
        free(perm);
    }

    const tmnt_code_exports *x = (const tmnt_code_exports *)(base + eh->entry);
    if (eh->entry > span - sizeof *x || x->magic != TMNT_CODE_MAGIC || x->version != TMNT_CODE_VERSION)
        fail("tmnt_code.so does not match this version of the app.\n\nMake it again with tools/make_android_files.py of this same version.");
    free(file);
    rt_log("[code] %s: %u KB at %p, %u functions\n", path, (unsigned)(span >> 10), (void *)base, *x->func_count);
    tmnt_code_mod = x;
    return x;
}

#endif
#endif
