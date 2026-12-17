/* Effective staged-patch reader. A single texture tier must qualify every
 * part of one profile: base, repaired or legacy Empire, or Republic. */
#pragma once
#include <bcrypt.h>
#include "streamed_assets.h"
#define TIE_TIER_COUNT 5u
#define TIE_ALL_TIERS_MASK ((uint8_t)((1u << TIE_TIER_COUNT) - 1u))
#define TIE_PACK_NONE   0
#define TIE_PACK_EMPIRE 1
#define TIE_PACK_CLONES 2

typedef struct ArchiveRow { uint64_t q[7]; uint32_t d[6]; } ArchiveRow;
_Static_assert(sizeof(ArchiveRow) == 80, "archive row");
typedef struct Proof
{
    wchar_t path[1024];
    ArchiveRow row;
    unsigned index;
    BY_HANDLE_FILE_INFORMATION info;
    int found;
} Proof;

#define ASSET_COUNT (sizeof assets / sizeof assets[0])
#define MAX_ASSET_COUNT 256u
_Static_assert(ASSET_COUNT <= MAX_ASSET_COUNT, "empire asset closure exceeds MAX_ASSET_COUNT");
_Static_assert(STREAMED_COUNT <= MAX_ASSET_COUNT, "streamed closure exceeds MAX_ASSET_COUNT");
_Static_assert(CLONE_ASSET_COUNT <= MAX_ASSET_COUNT, "clones asset closure exceeds MAX_ASSET_COUNT");

static Proof proofs[MAX_ASSET_COUNT];
static const Asset* activeAssets = assets;
static size_t activeAssetCount = ASSET_COUNT;
static int g_activePack = TIE_PACK_EMPIRE;
static char assetError[2400];

static int AssetError(const char* why, const Asset* a, const wchar_t* path)
{
    if (a)
    {
        char expected[384]; size_t pos = 0; expected[0] = 0;
        for (size_t i = 0; i < TIE_TIER_COUNT && a->hashes[i]; i++)
        {
            int dup = 0;
            for (size_t j = 0; j < i; j++) if (a->hashes[j] && !strcmp(a->hashes[i], a->hashes[j])) dup = 1;
            if (dup) continue;
            int n = snprintf(expected + pos, sizeof expected - pos, "%s%s", pos ? "|" : "", a->hashes[i]);
            if (n < 0 || (size_t)n >= sizeof expected - pos) break;
            pos += (size_t)n;
        }
        snprintf(assetError, sizeof assetError,
            "%s resource=%016llx type=%016llx part=%u expected_sha256=%s file=%ls",
            why, (unsigned long long)a->name, (unsigned long long)a->type, a->part, expected, path ? path : L"(no provider)");
    }
    else snprintf(assetError, sizeof assetError, "%s file=%ls", why, path ? path : L"(unknown)");
    return 0;
}
static NTSTATUS (WINAPI *openHash)(BCRYPT_ALG_HANDLE*, LPCWSTR, LPCWSTR, ULONG);
static NTSTATUS (WINAPI *hashBytes)(BCRYPT_ALG_HANDLE, PUCHAR, ULONG, PUCHAR, ULONG, PUCHAR, ULONG);
static NTSTATUS (WINAPI *closeHash)(BCRYPT_ALG_HANDLE, ULONG);
static BCRYPT_ALG_HANDLE sha;

static void CloseHashProvider(void)
{
    if (sha)
    {
        if (closeHash) closeHash(sha, 0);
        sha = NULL;
    }
}

static uint8_t Hash(const void* bytes, uint32_t size, const char* const hashes[TIE_TIER_COUNT])
{
    unsigned char digest[32]; char hex[65]; uint8_t mask = 0;
    static const unsigned char empty = 0;
    const unsigned char* input = size ? (const unsigned char*)bytes : &empty;
    if (!sha || !hashes || !input) return 0;
    for (unsigned t = 0; t < TIE_TIER_COUNT; t++) if (!hashes[t]) return 0;
    if (hashBytes(sha, NULL, 0, (PUCHAR)input, size, digest, sizeof digest) < 0) return 0;
    for (int i = 0; i < 32; i++) snprintf(hex + i*2, 3, "%02x", digest[i]);
    for (unsigned t = 0; t < TIE_TIER_COUNT; t++)
        if (!strcmp(hex, hashes[t])) mask |= (uint8_t)(1u << t);
    return mask;
}
static HANDLE OpenRead(const wchar_t* path)
{ return CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL); }
static int ReadAt(HANDLE file, uint64_t at, void* out, DWORD size)
{
    LARGE_INTEGER offset; offset.QuadPart = (LONGLONG)at; DWORD got = 0;
    return SetFilePointerEx(file, offset, NULL, FILE_BEGIN) && ReadFile(file, out, size, &got, NULL) && got == size;
}
static int SameInfo(const BY_HANDLE_FILE_INFORMATION* a, const BY_HANDLE_FILE_INFORMATION* b)
{
    return a->dwVolumeSerialNumber == b->dwVolumeSerialNumber && a->nFileIndexHigh == b->nFileIndexHigh &&
        a->nFileIndexLow == b->nFileIndexLow && a->nFileSizeHigh == b->nFileSizeHigh && a->nFileSizeLow == b->nFileSizeLow &&
        !memcmp(&a->ftLastWriteTime, &b->ftLastWriteTime, sizeof(FILETIME));
}
static int Part(Proof* p, const Asset* a, uint8_t* ioTierMask)
{
    const wchar_t* suffixes[] = {L"", L".stream", L".gpu_resources"}; wchar_t path[1100];
    if (swprintf(path, 1100, L"%ls%ls", p->path, suffixes[a->part]) < 0) return AssetError("payload path too long", a, p->path);
    HANDLE file = OpenRead(path);
    if (file == INVALID_HANDLE_VALUE) return AssetError("payload file missing or unreadable", a, path);
    BY_HANDLE_FILE_INFORMATION before, after; LARGE_INTEGER length;
    uint32_t size = p->row.d[a->part]; uint64_t offset = p->row.q[2+a->part];
    int ok = GetFileInformationByHandle(file, &before) && GetFileSizeEx(file, &length) && size <= 128u*1024*1024 &&
        offset <= (uint64_t)length.QuadPart && size <= (uint64_t)length.QuadPart-offset;
    void* bytes = (ok && size > 0) ? malloc(size) : NULL;
    uint8_t partMask = (ok && (size == 0 || (bytes && ReadAt(file, offset, bytes, size))))
        ? Hash(bytes, size, a->hashes) : 0u;
    int sameOk = (partMask != 0u) && GetFileInformationByHandle(file, &after) && SameInfo(&before, &after);
    free(bytes); CloseHandle(file);
    if (!sameOk) return AssetError("payload bounds/read/hash mismatch or file changed", a, path);
    if (ioTierMask)
    {
        *ioTierMask &= partMask;
        if (!*ioTierMask) return AssetError("inconsistent texture tier across staged closure", a, path);
    }
    p->info = after;
    return 1;
}
/* Only the private patch can qualify the extra effect. The Air Wing remains
 * usable on earlier Empire packs and does not claim any Clones resource. */
#define EWEB_GREEN 0x0534ff3653cc0ceeull
#define EWEB_RED 0xb77455620b3fe7edull
#define ALL_TIERS(h) {h,h,h,h,h}
static const Asset ewebAssets[] = {
    {EWEB_GREEN, 0xa8193123526fad64ull, 0, ALL_TIERS("f0e602df9b25cf35f80c7dd3c07739d572f3bcc2f99d14aaf39a391f984be8f6")},
    {EWEB_RED, 0xa8193123526fad64ull, 0, ALL_TIERS("20c746fddd887a9cbcb47ecd5e24326997d0d69dfc85bbac8039add29300059b")},
    {0x68e80476c1c602f5ull, 0xad9c6d9ed1e5e77aull, 0, ALL_TIERS("7e9c0e41bf5b7c158ed23a70e0e1678bb8070bcdff05288e2d207073194ff0c0")},
    {0x0e977c49db7604f9ull, 0xe0a48d0be9a7453full, 0, ALL_TIERS("cb6b995dcbeed6fecc3e985d173dc56fb654f421537b74b30f5aa3df0a9e2e16")},
    {0xdb66f264f91da01full, 0xeac0b497876adedfull, 0, ALL_TIERS("71e5a8a213efee63aca5d3c620a2b9d9062d84f3d825b63ae67f22b0d6a56678")},
    {0x1e07dc31d7a517c5ull, 0xeac0b497876adedfull, 0, ALL_TIERS("5c1c94813299b441f2933bb73a9346f5dc2b7918ce2b35cce34b74270bf81c2b")}
};
#undef ALL_TIERS
#define EWEB_COUNT (sizeof ewebAssets / sizeof ewebAssets[0])
static Proof ewebProofs[EWEB_COUNT];
static int ewebVerified;

static int CheckEwebAssets(void)
{
    for (size_t i = 0; i < EWEB_COUNT; i++)
    {
        const wchar_t* file = wcsrchr(ewebProofs[i].path, L'\\');
        if (!ewebProofs[i].found || !file || wcsncmp(file+1, L"9ba626afa44a3aa3.", 17) ||
            ewebProofs[i].row.d[1] || (i != 3 && ewebProofs[i].row.d[2]) ||
            !Part(&ewebProofs[i], &ewebAssets[i], NULL)) return 0;
    }
    return 1;
}

static int ProofsUnchanged(const Asset* set, const Proof* checked, size_t count)
{
    const wchar_t* suffixes[] = {L"", L".stream", L".gpu_resources"};
    size_t unique[MAX_ASSET_COUNT], files = 0;
    if (count > MAX_ASSET_COUNT) return 0;
    for (size_t i = 0; i < count; i++)
    {
        wchar_t path[1100]; BY_HANDLE_FILE_INFORMATION info;
        if (!checked[i].found) return AssetError("missing staged proof; restart required", &set[i], NULL);
        size_t k = 0;
        for (; k < files; ++k)
        {
            size_t j = unique[k];
            if (set[j].part != set[i].part || wcscmp(checked[j].path, checked[i].path)) continue;
            if (!SameInfo(&checked[j].info, &checked[i].info))
                return AssetError("inconsistent staged proofs; restart required", &set[i], checked[i].path);
            break;
        }
        if (k < files) continue;
        unique[files++] = i;
        if (swprintf(path, 1100, L"%ls%ls", checked[i].path, suffixes[set[i].part]) < 0)
            return AssetError("staged payload path too long", &set[i], checked[i].path);
        HANDLE file = OpenRead(path);
        int ok = file != INVALID_HANDLE_VALUE && GetFileInformationByHandle(file, &info) && SameInfo(&info, &checked[i].info);
        if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
        if (!ok) return AssetError("staged payload file missing or changed; restart required", &set[i], path);
    }
    return 1;
}
static int AssetsUnchanged(void)
{
    return ProofsUnchanged(activeAssets, proofs, activeAssetCount);
}

static int PatchName(const wchar_t* name, unsigned* index)
{
    if (wcslen(name) < 24) return 0;
    for (int i = 0; i < 16; i++) if (!((name[i] >= L'0' && name[i] <= L'9') || (name[i] >= L'a' && name[i] <= L'f'))) return 0;
    if (wcsncmp(name+16, L".patch_", 7)) return 0;
    unsigned n = 0;
    for (const wchar_t* s = name+23; *s; s++)
    {
        if (*s < L'0' || *s > L'9' || n > 100000) return 0;
        n = n*10 + (unsigned)(*s-L'0');
    }
    *index = n; return 1;
}
static int RecordRowInSet(
    const Asset* set,
    size_t setCount,
    Proof* setProofs,
    const ArchiveRow* row,
    const wchar_t* fileName,
    const wchar_t* fullPath,
    unsigned index)
{
    for (size_t i = 0; i < setCount; i++)
    {
        if (row->q[0] == set[i].name && row->q[1] == set[i].type)
        {
            Proof* p = &setProofs[i];
            const wchar_t* prior = wcsrchr(p->path, L'\\');
            if (p->found && (!prior || wcsncmp(prior+1, fileName, 16) || p->index == index))
                return AssetError("ambiguous archive provider", &set[i], fullPath);
            if (!p->found || index > p->index)
            {
                wcscpy(p->path, fullPath);
                p->row = *row;
                p->index = index;
                p->found = 1;
            }
        }
    }
    return 1;
}
static size_t MatchedParts(Proof* found, const Asset* set, size_t count)
{
    uint8_t tierMask = TIE_ALL_TIERS_MASK;
    for (size_t i = 0; i < count; ++i)
    {
        if (!found[i].found) return i;
        if (set != assets && set[i].type == 0xcd4238c6a0c69e32ull && found[i].row.d[1] && set[i].part != 1)
        {
            /* The stream must qualify in this same profile and tier mask. */
            size_t j = 0;
            for (; j < count; ++j)
                if (set[j].part == 1 && set[j].name == set[i].name && set[j].type == set[i].type &&
                    found[j].found && !wcscmp(found[j].path, found[i].path) &&
                    !memcmp(&found[j].row, &found[i].row, sizeof(ArchiveRow))) break;
            if (j == count)
            {
                AssetError("unverified texture stream", &set[i], found[i].path);
                return i;
            }
        }
        if (!Part(&found[i], &set[i], &tierMask)) return i;
    }
    return count;
}

static int ScanAssets(const wchar_t* directory)
{
    wchar_t pattern[1100]; WIN32_FIND_DATAW entry;
    static Proof empProofs[STREAMED_COUNT];
    static Proof clnProofs[CLONE_ASSET_COUNT];
    memset(proofs, 0, sizeof proofs);
    int unambiguous = 1;
    memset(ewebProofs, 0, sizeof ewebProofs);
    ewebVerified = 0;
    memset(empProofs, 0, sizeof empProofs);
    memset(clnProofs, 0, sizeof clnProofs);
    assetError[0] = 0;
    if (swprintf(pattern, 1100, L"%ls\\*.patch_*", directory) < 0) return AssetError("staged directory path too long", NULL, directory);
    HANDLE scan = FindFirstFileW(pattern, &entry);
    if (scan == INVALID_HANDLE_VALUE) return AssetError("no readable staged patches", &assets[0], directory);
    int ok = 1;
    do
    {
        unsigned index;
        if (entry.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY || !PatchName(entry.cFileName, &index)) continue;
        wchar_t path[1024]; uint32_t head[3]; LARGE_INTEGER size;
        if (swprintf(path, 1024, L"%ls\\%ls", directory, entry.cFileName) < 0) { ok = AssetError("archive path too long", NULL, entry.cFileName); break; }
        HANDLE file = OpenRead(path);
        if (file == INVALID_HANDLE_VALUE || !ReadAt(file, 0, head, sizeof head) || head[0] != 0xF0000011u ||
            head[1] > 100000 || head[2] > 1000000 || !GetFileSizeEx(file, &size) ||
            72ull+32ull*head[1]+80ull*head[2] > (uint64_t)size.QuadPart)
        { if (file != INVALID_HANDLE_VALUE) CloseHandle(file); ok = AssetError("archive missing/unreadable or invalid directory", NULL, path); break; }
        for (uint32_t r = 0; r < head[2] && ok; r++)
        {
            ArchiveRow row;
            if (!ReadAt(file, 72ull+32ull*head[1]+80ull*r, &row, sizeof row)) { ok = AssetError("archive row unreadable", NULL, path); break; }
            if (unambiguous && !RecordRowInSet(ewebAssets, EWEB_COUNT, ewebProofs, &row, entry.cFileName, path, index))
                unambiguous = 0;
            if (!RecordRowInSet(assets, ASSET_COUNT, empProofs, &row, entry.cFileName, path, index) ||
                !RecordRowInSet(streamedAssets + ASSET_COUNT, STREAMED_COUNT - ASSET_COUNT,
                                empProofs + ASSET_COUNT, &row, entry.cFileName, path, index)) { ok = 0; break; }
            if (!RecordRowInSet(cloneAssets, CLONE_ASSET_COUNT, clnProofs, &row, entry.cFileName, path, index)) { ok = 0; break; }
        }
        CloseHandle(file);
    } while (ok && FindNextFileW(scan, &entry));
    if (ok && GetLastError() != ERROR_NO_MORE_FILES) ok = AssetError("archive enumeration failed", NULL, directory);
    FindClose(scan);
    if (!ok) return 0;

    size_t empFound = 0, clnFound = 0;
    for (size_t i = 0; i < ASSET_COUNT; i++) if (empProofs[i].found) empFound++;
    for (size_t i = 0; i < CLONE_ASSET_COUNT; i++) if (clnProofs[i].found) clnFound++;

    if (empFound == ASSET_COUNT)
    {
        /* Each profile must match one tier across all of its parts. */
        const Asset* set = streamedAssets;
        size_t count = STREAMED_COUNT;
        size_t matched = MatchedParts(empProofs, set, count);
        if (matched != count)
        {
            char bestError[sizeof assetError];
            memcpy(bestError, assetError, sizeof bestError);
            set = repairedStreamedAssets;
            size_t repaired = MatchedParts(empProofs, set, REPAIRED_STREAMED_COUNT);
            if (repaired == REPAIRED_STREAMED_COUNT)
                matched = repaired;
            else
            {
                if (repaired > matched)
                {
                    matched = repaired;
                    memcpy(bestError, assetError, sizeof bestError);
                }
                set = assets;
                count = ASSET_COUNT;
                size_t legacy = MatchedParts(empProofs, set, count);
                if (legacy != count && matched >= legacy)
                    memcpy(assetError, bestError, sizeof assetError);
                matched = legacy;
            }
        }
        if (matched == count)
        {
            memcpy(proofs, empProofs, count * sizeof *proofs);
            activeAssets = set;
            activeAssetCount = count;
            g_activePack = TIE_PACK_EMPIRE;
            ewebVerified = unambiguous && CheckEwebAssets();
            assetError[0] = 0;
            return 1;
        }
        if (clnFound < CLONE_ASSET_COUNT) return 0;
    }

    if (clnFound == CLONE_ASSET_COUNT)
    {
        if (MatchedParts(clnProofs, cloneAssets, CLONE_ASSET_COUNT) == CLONE_ASSET_COUNT)
        {
            memcpy(proofs, clnProofs, sizeof clnProofs);
            activeAssets = cloneAssets;
            activeAssetCount = CLONE_ASSET_COUNT;
            g_activePack = TIE_PACK_CLONES;
            assetError[0] = 0;
            return 1;
        }
        return 0;
    }

    if (clnFound > empFound)
    {
        for (size_t i = 0; i < CLONE_ASSET_COUNT; i++)
            if (!clnProofs[i].found) return AssetError("missing staged resource", &cloneAssets[i], NULL);
    }
    for (size_t i = 0; i < ASSET_COUNT; i++)
        if (!empProofs[i].found) return AssetError("missing staged resource", &assets[i], NULL);
    return 0;
}
