/* Convert an assembled intrinsic stub object (ELF64, little endian) into a C
   header of byte arrays, one per lr_stub_<name>_begin/_end symbol pair.

   Usage: liric_stub_blobs <stubs.o> <array-prefix> <guard> <source.S>

   Object emission copies these bytes for any target on any host, so a stub
   must be self-contained: relocations against .text are rejected. */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct stub {
    char name[128];
    uint64_t begin;
    uint64_t end;
    int has_begin;
    int has_end;
} stub_t;

static const uint8_t *g_obj;
static size_t g_len;

static uint64_t rd(uint64_t off, unsigned n) {
    uint64_t v = 0;
    if (off + n > g_len) {
        fprintf(stderr, "truncated ELF object\n");
        exit(1);
    }
    for (unsigned i = 0; i < n; i++)
        v |= (uint64_t)g_obj[off + i] << (8u * i);
    return v;
}

static const char *str_at(uint64_t strtab_off, uint64_t strtab_size,
                          uint64_t idx) {
    if (idx >= strtab_size || strtab_off + strtab_size > g_len)
        return "";
    return (const char *)g_obj + strtab_off + idx;
}

static int split_stub_symbol(const char *sym, char *name, size_t cap,
                             int *is_end) {
    const char *p = sym;
    size_t n;
    if (*p == '_')
        p++;
    if (strncmp(p, "lr_stub_", 8) != 0)
        return 0;
    p += 8;
    n = strlen(p);
    if (n > 6 && strcmp(p + n - 6, "_begin") == 0) {
        n -= 6;
        *is_end = 0;
    } else if (n > 4 && strcmp(p + n - 4, "_end") == 0) {
        n -= 4;
        *is_end = 1;
    } else {
        return 0;
    }
    if (n == 0 || n >= cap)
        return 0;
    memcpy(name, p, n);
    name[n] = '\0';
    return 1;
}

static int cmp_stub(const void *a, const void *b) {
    const stub_t *x = a, *y = b;
    return (x->begin > y->begin) - (x->begin < y->begin);
}

int main(int argc, char **argv) {
    FILE *f;
    long flen;
    uint8_t *buf;
    uint64_t shoff, shentsize, shnum, shstrndx, shstr_off, shstr_size;
    uint64_t text_idx = 0, text_off = 0, text_size = 0;
    uint64_t symtab_idx = 0;
    stub_t *stubs = NULL;
    size_t nstubs = 0, capstubs = 0;

    if (argc != 5) {
        fprintf(stderr,
                "usage: %s <stubs.o> <array-prefix> <guard> <source.S>\n",
                argv[0]);
        return 2;
    }
    f = fopen(argv[1], "rb");
    if (!f || fseek(f, 0, SEEK_END) != 0 || (flen = ftell(f)) <= 0 ||
        fseek(f, 0, SEEK_SET) != 0) {
        fprintf(stderr, "cannot read %s\n", argv[1]);
        return 1;
    }
    buf = malloc((size_t)flen);
    if (!buf || fread(buf, 1, (size_t)flen, f) != (size_t)flen) {
        fprintf(stderr, "cannot read %s\n", argv[1]);
        return 1;
    }
    fclose(f);
    g_obj = buf;
    g_len = (size_t)flen;

    if (g_len < 64 || memcmp(buf, "\177ELF", 4) != 0 || buf[4] != 2 ||
        buf[5] != 1) {
        fprintf(stderr, "%s is not a little-endian ELF64 object\n", argv[1]);
        return 1;
    }
    shoff = rd(0x28, 8);
    shentsize = rd(0x3a, 2);
    shnum = rd(0x3c, 2);
    shstrndx = rd(0x3e, 2);
    shstr_off = rd(shoff + shstrndx * shentsize + 24, 8);
    shstr_size = rd(shoff + shstrndx * shentsize + 32, 8);

    for (uint64_t i = 0; i < shnum; i++) {
        uint64_t sh = shoff + i * shentsize;
        uint32_t type = (uint32_t)rd(sh + 4, 4);
        const char *nm = str_at(shstr_off, shstr_size, rd(sh, 4));
        if (strcmp(nm, ".text") == 0) {
            text_idx = i;
            text_off = rd(sh + 24, 8);
            text_size = rd(sh + 32, 8);
        }
        if (type == 2)
            symtab_idx = i;
    }
    if (!text_idx || !symtab_idx) {
        fprintf(stderr, "missing .text or .symtab\n");
        return 1;
    }
    for (uint64_t i = 0; i < shnum; i++) {
        uint64_t sh = shoff + i * shentsize;
        uint32_t type = (uint32_t)rd(sh + 4, 4);
        if ((type == 4 || type == 9) && rd(sh + 44, 4) == text_idx &&
            rd(sh + 32, 8) != 0) {
            fprintf(stderr, "stub code has relocations; stubs must be "
                            "self-contained\n");
            return 1;
        }
    }

    {
        uint64_t sh = shoff + symtab_idx * shentsize;
        uint64_t sym_off = rd(sh + 24, 8), sym_size = rd(sh + 32, 8);
        uint64_t strsh = shoff + rd(sh + 40, 4) * shentsize;
        uint64_t str_off = rd(strsh + 24, 8), str_size = rd(strsh + 32, 8);
        for (uint64_t s = sym_off; s + 24 <= sym_off + sym_size; s += 24) {
            char name[128];
            int is_end = 0;
            size_t k;
            const char *sn = str_at(str_off, str_size, rd(s, 4));
            if (rd(s + 6, 2) != text_idx ||
                !split_stub_symbol(sn, name, sizeof(name), &is_end))
                continue;
            for (k = 0; k < nstubs; k++) {
                if (strcmp(stubs[k].name, name) == 0)
                    break;
            }
            if (k == nstubs) {
                if (nstubs == capstubs) {
                    capstubs = capstubs ? capstubs * 2 : 64;
                    stubs = realloc(stubs, capstubs * sizeof(*stubs));
                    if (!stubs)
                        return 1;
                }
                memset(&stubs[nstubs], 0, sizeof(*stubs));
                strcpy(stubs[nstubs].name, name);
                nstubs++;
            }
            if (is_end) {
                stubs[k].end = rd(s + 8, 8);
                stubs[k].has_end = 1;
            } else {
                stubs[k].begin = rd(s + 8, 8);
                stubs[k].has_begin = 1;
            }
        }
    }
    for (size_t k = 0; k < nstubs; k++) {
        if (!stubs[k].has_begin || !stubs[k].has_end ||
            stubs[k].end <= stubs[k].begin || stubs[k].end > text_size) {
            fprintf(stderr, "bad symbol pair for stub %s\n", stubs[k].name);
            return 1;
        }
    }
    qsort(stubs, nstubs, sizeof(*stubs), cmp_stub);

    printf("/* Generated from %s\n"
           "   Do not edit by hand. Regenerate with liric_stub_blobs, see\n"
           "   tools/liric_stub_blobs.c and the intrinsic_blobs_current test. */\n\n",
           argv[4]);
    printf("#ifndef %s\n#define %s\n\n#include <stdint.h>\n", argv[3], argv[3]);
    for (size_t k = 0; k < nstubs; k++) {
        printf("\nstatic const uint8_t %s%s[] = {\n", argv[2], stubs[k].name);
        for (uint64_t o = stubs[k].begin; o < stubs[k].end; o++) {
            uint64_t col = (o - stubs[k].begin) % 12;
            printf("%s0x%02x%s", col == 0 ? "    " : "",
                   (unsigned)rd(text_off + o, 1),
                   o + 1 == stubs[k].end ? "\n" : (col == 11 ? ",\n" : ","));
        }
        printf("};\n");
    }
    printf("\n#endif\n");
    free(stubs);
    free(buf);
    return 0;
}
