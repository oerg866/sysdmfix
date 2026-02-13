#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdlib.h>
#include <malloc.h>
#include <assert.h>
#include <io.h>

#define ARRAY_SIZE(a) (sizeof(a) / sizeof(a[0]))

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef int16_t i16;
typedef int32_t i32;

static void write8 (u8 *data, u32 offset, u8  value)    { memcpy (&data[offset], (u8*) &value, sizeof(value)); }
static void write16(u8 *data, u32 offset, u16 value)    { memcpy (&data[offset], (u8*) &value, sizeof(value)); }
static void write32(u8 *data, u32 offset, u32 value)    { memcpy (&data[offset], (u8*) &value, sizeof(value)); }

static u8   read8  (u8 *data, u32 offset)               { return *((u8*)  (&data[offset])); }
static u16  read16 (u8 *data, u32 offset)               { return *((u16*) (&data[offset])); }
static u32  read32 (u8 *data, u32 offset)               { return *((u32*) (&data[offset])); }

static long filesize(FILE *f) {
    long cur = ftell(f);
    long ret = 0;
    fseek(f, 0, SEEK_END);
    ret = ftell(f);
    fseek(f, cur, SEEK_SET);
    return ret;
}

static u8 *openAndReadWholeFile(const char *fname, long *size) {
    FILE *in = NULL;
    u8 *data = NULL;

    assert(fname != NULL);
    assert(size != NULL);

    in = fopen(fname, "rb");

    if (in == NULL) {
        goto error;
    }

    *size = filesize(in);

    if (*size <= 0)
        goto error;
    
    data = calloc(*size, 1);

    if (data == NULL)
        goto error;

    if (fread(data, 1, *size, in) != *size)
        goto error;

    fclose(in);
    return data;

error:
    perror("Error reading file");
    free(data);
    fclose(in);
    *size = -1;
    return NULL;
}

static bool openAndWriteWholeFile(const char *fname, const u8 *data, long size) {
    FILE *file = NULL;

    assert(fname != NULL);
    assert(data != NULL);
    assert(size > 0);

    file = fopen(fname, "wb");

    if (file == NULL) {
        goto error;
    }

    if (fwrite(data, 1, size, file) != size)
        goto error;

    fclose(file);
    return true;

error:
    perror("Error writing file");
    
    if (file != NULL)
        fclose(file);
    return false;
}


typedef struct { u8 byte; u8 mask; } pattern;

static const pattern pattern1[] = { 
    {0x9A, 0xFF},   /* call GETTICKCOUNT */
    {0x04, 0x00},
    {0x00, 0x00},
    {0x81, 0x00},
    {0x34, 0x00},
    {0x2B, 0xFF},   /* sub ax, word_3386C */
    {0x06, 0xFF},
    {0xFC, 0x00},
    {0x29, 0x00},
    {0x1B, 0xFF},   /* sbb dx, word_3386E */
    {0x16, 0xFF},
    {0xFE, 0x00},
    {0x29, 0x00},
    {0x0B, 0xFF},   /* or dx, dx */
    {0xD2, 0xFF},
    {0x75, 0xFF},   /* jz short loc_503C */
    {0x05, 0x00},
    {0x3D, 0xFF},   /* cmp ax, 3000 */
    {0xB8, 0x00},
    {0x0B, 0x00},   
    {0x72, 0xFF},   /* jz short loc_5026 */
    {0xEA, 0x00}
};
static const size_t pattern1Size = ARRAY_SIZE(pattern1);

static const pattern pattern2[] = { 
    {0x9A, 0xFF},   /* call GETTICKCOUNT */
    {0x04, 0x00},
    {0x00, 0x00},
    {0x81, 0x00},
    {0x34, 0x00},
    {0x2B, 0xFF},   /* sub ax, [bp-4] */
    {0x46, 0xFF},
    {0xFC, 0x00},
    {0x1B, 0xFF},   /* sbb dx, [bp-2] */
    {0x56, 0xFF},
    {0xFE, 0x00},
    {0x0B, 0xFF},   /* or dx, dx */
    {0xD2, 0xFF},
    {0x0F, 0xFF},   /* jnz loc_50F0 */
    {0x85, 0xFF},
    {0x30, 0x00},
    {0xFF, 0x00},
    {0x3D, 0xFF},   /* cmp ax, 5000 */
    {0x88, 0x00},
    {0x13, 0x00},   
    {0x72, 0xFF},   /* jz short loc_51AF */
    {0xEA, 0x00}
};
static const size_t pattern2Size = ARRAY_SIZE(pattern2);

/* Finds a byte pattern with mask in some data, returns NULL if not found */
u8 *findPattern(const u8 *haystack, const pattern *needle, size_t haystackSize, size_t needleSize) {
    const u8 *ceiling = haystack + haystackSize;
    const u8 *original = haystack;

    assert(haystack != NULL);
    assert(needle != NULL); 
    assert(needleSize <= haystackSize);
    assert(needleSize != 0);
    
    while (haystack + needleSize <= ceiling) {
        /* Compare with mask */
        u32 i;
        bool found = true;

        for (i = 0; i < needleSize; i++) {
            if ((haystack[i] & needle[i].mask) != (needle[i].byte & needle[i].mask)) {
                found = false;
                break;
            }
        }

        if (found) {
            printf("Pattern found at index %lx\n", (unsigned long) (haystack - original));
            return (u8*) haystack;
        }

        haystack++;
    }

    return NULL;
}


bool fileExists(const char *path) {
    return access(path, F_OK) == 0;
}

bool patchSysdmCpl(const char *fname, const char *fnameOut) {
    u8 *data = NULL;
    long dataSize = 0;
    u8 *pattern1Loc = NULL;
    u8 *pattern2Loc = NULL;
    u16 oldWord;
    bool result = false;
    assert(fname != NULL);

    printf("Patching %s\n", fname);

    // If FNAME OUT is NULL, then we patch the original file
    if (fnameOut == NULL) {
        fnameOut = fname;
    }

    data = openAndReadWholeFile(fname, &dataSize);

    assert (data != NULL);

    pattern1Loc = findPattern(data, pattern1, dataSize, pattern1Size);
    pattern2Loc = findPattern(data, pattern2, dataSize, pattern2Size);

    if (pattern1Loc == NULL && pattern2Loc == NULL) {
        printf("Patchable patterns not found!\n");
        printf("Is the file already patched?\n");
        return false;
    }

    if (pattern2Loc == NULL) {
        printf("Second pattern not found - this is probably a Windows ME file\n");
    }

    // 2x Nop instruction at Pattern 1 + 0x14
    oldWord = read16(pattern1Loc, 0x14);
    write16(pattern1Loc, 0x14, 0x9090);
    printf("Pattern 1 bytes %04x patched with %04x\n", oldWord, 0x9090);

    if (pattern2Loc != NULL) {
        // 2x Nop instruction at Pattern 2 + 0x14
        oldWord = read16(pattern2Loc, 0x14);
        write16(pattern2Loc, 0x14, 0x9090);
        printf("Pattern 2 bytes %04x patched with %04x\n", oldWord, 0x9090);
    }

    result = openAndWriteWholeFile(fnameOut, data, dataSize);

    free(data);
    return result;
}

int main(int argc, char *argv[]) {
    const char *sysdmCpl = NULL;
    const char *sysdmCplOut = NULL;

    printf("SysdmFix - Windows 98/98SE SysDM Detection Speed Patch\n");
    printf("(C) 2026 E. Voirin (oerg866)\n");
    printf("---------------------------------------------------------\n");
    printf("\n");

    if (argc >= 2) {
        sysdmCpl = argv[1];
    }
    
    if (argc == 3) {
        sysdmCplOut = argv[2];
    }

    if (!fileExists(sysdmCpl)) {
        printf("Error: SYSDM.CPL (%s) not found\n", sysdmCpl);
        return -1;
    }

    /* Rudimentary usage :-) */

    if (argc == 2 && 0 == strcmp("/?", argv[1])) {
        printf("sysdmfix\n");
        printf("sysdmfix <sysdm.cpl input> [sysdm.cpl output]\n");
        printf("\n");
        return -1;
    }

    /* Do the actual patching */
    
    if (!patchSysdmCpl(sysdmCpl, sysdmCplOut)) {
        printf("SYSDM.CPL patching failed!\n");
    }

    return 0;
}
