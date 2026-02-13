#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdlib.h>
#include <malloc.h>
#include <assert.h>
#include <io.h>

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

static u32  getAbsoluteTargetFromCallInstruction32(u8 *data, u32 eip) {
    u8 *dataAtCallInstruction = data + eip;

    assert(data != NULL);
    assert(dataAtCallInstruction[0] == 0xe8);

    return eip + read32(dataAtCallInstruction, 1) + sizeof(u32) + 1;
}

static u32  calcDestinationFromCallInstruction32(u32 eip, u32 target) {
    return target - (eip + sizeof(u32) + 1);
}

static void patchCall32(u8 *data, u32 eip, u32 newTarget) {
    u8 *dataAtCallInstruction = data + eip;

    assert(data != NULL);
    assert(dataAtCallInstruction[0] == 0xe8);

    printf("Patching call at %x to %x, ", eip, getAbsoluteTargetFromCallInstruction32(data, eip));
    write32(dataAtCallInstruction, 1, calcDestinationFromCallInstruction32(eip, newTarget));
    printf("new target: %x\n", getAbsoluteTargetFromCallInstruction32(data, eip));

}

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


#if 0

/* Patch VMOUSE.VXD to fix mouse being faster in Windows than in DOS */
bool patchVmouseVxd(const char *fname) {
    mfContext ctx = {0};
    u8 *data = NULL;
    long dataSize = 0;

    char fname_bak[] = "VMOUSE.BAK";

    /* Open and read VMOUSE VXD file */

    printf("Patching %s\n", fname);
    data = openAndReadWholeFile(fname, &dataSize);

    if (data == NULL)
        goto cleanup;

    /* File is read, check if it is already patched */

    if (NULL != findBytes(data, (const u8*) "Oerg866", dataSize, 7)) {
        printf("ERROR: File %s is already patched!\n", fname);
        goto cleanup;
    }

    /* Back up the file before doing anything */
    
    openAndWriteWholeFile(fname_bak, data, dataSize);

    /* Open file header */

    ctx.leOffset = read16(data, 0x3C);
    if (0 != memcmp(&data[ctx.leOffset], "LE", 2)) {
        printf("Header check failed\n");
        goto cleanup;
    }

    /* Valid LE File, get object table */

    ctx.objectTableOffset = ctx.leOffset + read32(data, ctx.leOffset + 0x40);
    ctx.objectTableCount = read32(data, ctx.leOffset + 0x44);

    /* Size of 1 data / code page and offset of first page */

    ctx.pageSize = read32(data, ctx.leOffset + 0x28);
    ctx.pageDataStart = read32(data, ctx.leOffset + 0x80);


    /* Find PCOD object */

    for (u32 i = 0; i < ctx.objectTableCount; i++) {
        u32 tableEntryOffset = ctx.objectTableOffset + i * VXD_OBJ_TABLE_ENTRY_SIZE;
        u8 *entry = data + tableEntryOffset;
        if (0 == memcmp(entry + 0x14, "PCOD", 4)) {
            printf("PCOD object found at %08x\n", tableEntryOffset);
            ctx.pcodTableEntryOffset = tableEntryOffset;
            break;
        }
    }

    /* PCOD object found, let's find it in the file */

    ctx.pcodSize = read32(data, ctx.pcodTableEntryOffset + 0);
    ctx.pcodPageCount = read32(data, ctx.pcodTableEntryOffset + 0x10);
    ctx.pcodPaddedSize = ctx.pageSize * ctx.pcodPageCount;
    ctx.pcodFirstPageIndex = read32(data, ctx.pcodTableEntryOffset + 0x0C);

    printf("PCOD object size: %x, padded size: %x, page table index %x\n", ctx.pcodSize, ctx.pcodPaddedSize, ctx.pcodFirstPageIndex);

    /* Find the page in the file, page index is 1-based */

    ctx.pcodOffset = ctx.pageDataStart + ctx.pageSize * (ctx.pcodFirstPageIndex - 1);
    ctx.pcodData = data + ctx.pcodOffset;
    ctx.pcodPatchOffset = ctx.pcodOffset + ctx.pcodSize;
    ctx.pcodPatchData = data + ctx.pcodPatchOffset;

    printf("PCOD Absolute offset in file: %x\n", ctx.pcodOffset);

    /* We need enough space, 64 bytes to be sure */

    if ((ctx.pcodPaddedSize - ctx.pcodSize) < 64) {
        printf("ERROR: Not enough padding in PCOD page to patch the file\n");
        goto cleanup;
    }

    /* increase size of pcod segment so we can put our patch in */
    
    ctx.pcodSize += 64;
    write32(data, ctx.pcodTableEntryOffset, ctx.pcodSize);

    /* Find binary patterns */
    
    /*  End of initMouseSens function, the only part of it that is unique and overlaps between 98SE and ME
        PCOD:C000238F                 mov     si, ax
        PCOD:C0002392                 mov     [edx+1Ch], esi
        PCOD:C0002395                 clc
        PCOD:C0002396                 retn
    */
    const u8 initMouseSensPattern[] = { 0x66, 0x8b, 0xf0, 0x89, 0x72, 0x1c, 0xf8, 0xc3 };

    /*  Middle of ChangeMouseSens function, right inbetween the two calls to modify
        PCOD:C000147C                 mov     esi, eax
        PCOD:C000147E                 movzx   eax, word ptr [ebp+18h]
        PCOD:C0001482                 cmp     eax, edi
        PCOD:C0001484                 jb      short loc_C0001488
        PCOD:C0001486                 mov     eax, edi
        PCOD:C0001488
        PCOD:C0001488 loc_C0001488:                           ; CODE XREF: PCOD:C0001484↑j
        PCOD:C0001488                 mov     [edx+6Fh], al
    */
    const u8 changeMouseSensPattern[] = { 0x8B, 0xF0, 0x0F, 0xB7, 0x45, 0x18, 0x3B };

    u8 *initMouseSensCode = findBytes(ctx.pcodData, initMouseSensPattern, ctx.pcodSize, sizeof(initMouseSensPattern));
    u8 *changeMouseSensCode = findBytes(ctx.pcodData, changeMouseSensPattern, ctx.pcodSize, sizeof(changeMouseSensPattern));

    if (initMouseSensCode == NULL || changeMouseSensCode == NULL) {
        printf("Function not found in file.\n");
        goto cleanup;
    }

    /* Patch the 4 calls */

    u32 callsToPatch[4];

    callsToPatch[0] = initMouseSensCode - data - 0x19; /* Init Mouse Sens: call for X axis */
    callsToPatch[1] = initMouseSensCode - data - 0x05; /* Init Mouse Sens: call for Y axis */
    callsToPatch[2] = changeMouseSensCode - data - 0x05; /* Change Mouse Sens: Call for X axis */
    callsToPatch[3] = changeMouseSensCode - data + 0x0f; /* Change Mouse Sens: Call for Y axis */

    u32 originalCallDest = getAbsoluteTargetFromCallInstruction32(data, callsToPatch[0]);

    printf("Original CalculateMouseSpeed Function Location: %x\n", originalCallDest);

    for (int i = 0; i < 4; i++) {
        patchCall32(data, callsToPatch[i], ctx.pcodPatchOffset);
    }

    u8 patchCode[] = {
        0x53,                           /* push ebx */
        0x83, 0x7b, 0x0c, 0x01,         /* cmp dword ptr [ebx+0Ch], 1 */
        0x74, 0x02,                     /* jz short NoSysVM */
        0xd1, 0xe0,                     /* shl eax, 1 */
        /* NoSysVM: */
        0xe8, 0x00, 0x00, 0x00, 0x00,   /* call CalculateSensitivity ; We need to patch this Offset */
        0x5b,                           /* pop ebx */
        0xc3,                           /* ret */
        /* Signature to detect if file is already patched */
        0x4F, 0x65, 0x72, 0x67, 0x38, 0x36, 0x36 /* ASCII 'Oerg866' */
    };

    /* Copy the patch code into the patch offset in the pcod object */
    memcpy(ctx.pcodPatchData, patchCode, sizeof(patchCode));

    /* Our patch code has a call to the original function, so we need to patch in that address */
    patchCall32(data, ctx.pcodPatchOffset + 0x09, originalCallDest);

    if (!openAndWriteWholeFile(fname, data, dataSize)) {
        printf("Error writing the patched data to the file!\n");
        goto cleanup;
    }

    return true;

cleanup:
    free(data);
    return false;
}


static void msmouseOverwriteAccelProfiles(u8 *mouseCurveDataTable, const u8 *newCurve) {
    for (int i = 0; i < 4; i++) {
        u8 *curveToPatch = mouseCurveDataTable + MSMOUSE_CURVE_LENGTH * i;
        memcpy(curveToPatch, newCurve, MSMOUSE_CURVE_LENGTH);
    }
}

static u8 *msmouseFindAndPatchAccelCurveTable(u8 *data, long dataSize, const u8 *curveToFind, const u8* unacceleratedCurve) {
    u8 *curveTable = findBytes(data, curveToFind, dataSize, MSMOUSE_CURVE_LENGTH);

    if (curveTable == NULL) {
        printf("Mouse acceleration curves not found!\n");
        return NULL;
    }

    curveTable -= 3 * MSMOUSE_CURVE_LENGTH;

    printf("Patching mouse acceleration curve table at %x\n", curveTable - data);

    msmouseOverwriteAccelProfiles(curveTable, unacceleratedCurve);

    return curveTable;
}

static bool patchMsmouseVxd(const char *fname) {
    const char patchMarker[] = "MSMINI Unaccelerated by Oerg866";
    const char fname_bak[] = "MSMOUSE.BAK";
    u8 *data = NULL;
    long dataSize = 0;


    assert(fname != NULL);

    printf("Patching %s\n", fname);

    data = openAndReadWholeFile(fname, &dataSize);

    if (data == NULL)
        goto cleanup;

    /* Find version information */

    char *fileDescription = (char *) findBytes(data, (const u8 *)"FileDescription", dataSize, strlen("FileDescription") + 1);

    if (fileDescription == NULL)
        goto cleanup;

    /* Check for patch marker */

    fileDescription += strlen("FileDescription") + 1;

    printf("Driver: %s\n", fileDescription);

    if (0 == strcmp(fileDescription, patchMarker)) {
        printf("Error: File %s is already patched!\n", fname);
        goto cleanup;
    }

    /* Back up the file before doing anything */
    
    openAndWriteWholeFile(fname_bak, data, dataSize);

    /* Find mouse acceleration curves to patch*/

    u8 mouseCurveTable1Entry4[] = { 0x01, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F };
    u8 mouseCurveTable2Entry4[] = { 0x10, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F };

    u8 mouseCurveTable1Unaccel[] = { 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01 };
    u8 mouseCurveTable2Unaccel[] = { 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10 };

    

    /* The first curve table exists twice */

    u8 *mouseCurveData = data;

    long leftAfterSearch = dataSize;

    for (int i = 0; i < 2; i++) {
        mouseCurveData = msmouseFindAndPatchAccelCurveTable(mouseCurveData, leftAfterSearch, mouseCurveTable1Entry4, mouseCurveTable1Unaccel) + MSMOUSE_CURVE_LENGTH;
        leftAfterSearch = dataSize - (mouseCurveData - data);

        if (leftAfterSearch < 0 || mouseCurveData == NULL)
            goto cleanup;

        mouseCurveData += MSMOUSE_CURVE_LENGTH * 4;
    }

    /* Second curve only once */

    if (msmouseFindAndPatchAccelCurveTable(data, dataSize, mouseCurveTable2Entry4, mouseCurveTable2Unaccel) == NULL)
        goto cleanup;

    /* Add marker so we know the file is patched */
    sprintf(fileDescription, "%s", patchMarker);

    /* Write out patched file */

    if (!openAndWriteWholeFile(fname, data, dataSize))
        goto cleanup;

    free(data);
    return true;


cleanup:
    free(data);
    return false;
}

#endif

#define ARRAY_SIZE(a) (sizeof(a) / sizeof(a[0]))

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

    if (pattern1Loc == NULL || pattern2Loc == NULL) {
        printf("One (or more) patterns not found!\n");
        printf("Is the file already patched?\n");
        return false;
    }

    // 2x Nop instruction at Pattern 1 + 0x14
    oldWord = read16(pattern1Loc, 0x14);
    write16(pattern1Loc, 0x14, 0x9090);
    printf("Pattern 1 bytes %04x patched with %04x\n", oldWord, 0x9090);

    // 2x Nop instruction at Pattern 2 + 0x14
    oldWord = read16(pattern2Loc, 0x14);
    write16(pattern2Loc, 0x14, 0x9090);
    printf("Pattern 2 bytes %04x patched with %04x\n", oldWord, 0x9090);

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
