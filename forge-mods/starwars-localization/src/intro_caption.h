#ifndef SW_LOC_INTRO_CAPTION_H
#define SW_LOC_INTRO_CAPTION_H

/* The text table may outlive a missing or superseded movie. Resolve the actual
 * BINK winner by patch priority and hash only its stream extent, never the
 * containing archive (offsets and neighbouring textures differ between tiers).
 * Any error keeps the game's normal narration available. */
#define SW_LOC_INTRO_ID 0xE7E443A0u
#define SW_LOC_MOVIE_NAME 0xC4038098EC6384ABULL
#define SW_LOC_MOVIE_TYPE 0x5EE65304478F8DB5ULL

static int SwLocKnownExtent(const char* path, uint64_t offset, uint32_t length, const char* expected) {
    if (!expected || offset > INT64_MAX - length) return 0;
    FILE* stream = fopen(path, "rb");
    if (!stream) return 0;

    /* Keep the standard ModKit link line. BCrypt is provided by Windows. */
    int matched = 0;
    HMODULE module = LoadLibraryExW(L"bcrypt.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (module) {
        typedef NTSTATUS (WINAPI *Open)(BCRYPT_ALG_HANDLE*, LPCWSTR, LPCWSTR, ULONG);
        typedef NTSTATUS (WINAPI *Create)(BCRYPT_ALG_HANDLE, BCRYPT_HASH_HANDLE*, PUCHAR, ULONG, PUCHAR, ULONG, ULONG);
        typedef NTSTATUS (WINAPI *Update)(BCRYPT_HASH_HANDLE, PUCHAR, ULONG, ULONG);
        typedef NTSTATUS (WINAPI *Destroy)(BCRYPT_HASH_HANDLE);
        typedef NTSTATUS (WINAPI *Close)(BCRYPT_ALG_HANDLE, ULONG);
        Open openAlg = (void*)GetProcAddress(module, "BCryptOpenAlgorithmProvider");
        Create create = (void*)GetProcAddress(module, "BCryptCreateHash");
        Update update = (void*)GetProcAddress(module, "BCryptHashData");
        Update finish = (void*)GetProcAddress(module, "BCryptFinishHash");
        Destroy destroy = (void*)GetProcAddress(module, "BCryptDestroyHash");
        Close closeAlg = (void*)GetProcAddress(module, "BCryptCloseAlgorithmProvider");
        BCRYPT_ALG_HANDLE alg = NULL;
        BCRYPT_HASH_HANDLE hash = NULL;
        if (openAlg && create && update && finish && destroy && closeAlg &&
            _fseeki64(stream, (int64_t)offset, SEEK_SET) == 0 &&
            openAlg(&alg, BCRYPT_SHA256_ALGORITHM, NULL, 0) >= 0 &&
            create(alg, &hash, NULL, 0, NULL, 0, 0) >= 0) {
            uint8_t buf[32768], digest[32];
            while (length) {
                uint32_t count = length > sizeof buf ? (uint32_t)sizeof buf : length;
                if (fread(buf, 1, count, stream) != count || update(hash, buf, count, 0) < 0) break;
                length -= count;
            }
            if (length == 0 && finish(hash, digest, sizeof digest, 0) >= 0) {
                char hex[65];
                for (int k = 0; k < 32; k++) snprintf(hex + k*2, 3, "%02x", digest[k]);
                matched = strcmp(hex, expected) == 0;
            }
        }
        if (hash) destroy(hash);
        if (alg) closeAlg(alg, 0);
        FreeLibrary(module);
    }
    fclose(stream);
    return matched;
}

static int SwLocKnownMovie(const char* patch, uint64_t offset, uint32_t length, SwLocMode mode) {
    const char* expected = NULL;
    if (mode == SW_LOC_MODE_CLONES && length == 75998476u)
        expected = "df091b53441b89214c294f9c043a04ba87745a7ac73816fe1776e1fa5ffe2368";
    if (mode == SW_LOC_MODE_EMPIRE && length == 34746932u)
        expected = "90fc8df0abfee0891ed6329b0ee2c3fd6e9ebf5b33b97d4ca498e9b742ec849e";
    if (!expected || offset > INT64_MAX - length) return 0;
    char companion[MAX_PATH + 8];
    int n = snprintf(companion, sizeof companion, "%s.stream", patch);
    if (n < 0 || (size_t)n >= sizeof companion) return 0;
    return SwLocKnownExtent(companion, offset, length, expected);
}

/* 0 = absent, 1 = recognized, -1 = unknown winner or unreadable directory. */
static int SwLocMovieInPatch(const char* path, SwLocMode mode) {
    FILE* fp = fopen(path, "rb");
    if (!fp) return -1;
    uint8_t header[72], row[80];
    int result = -1;
    if (fread(header, 1, sizeof header, fp) == sizeof header &&
        SwLocReadU32(header) == SW_LOC_ARCHIVE_MAGIC) {
        uint32_t nt = SwLocReadU32(header + 4), nf = SwLocReadU32(header + 8);
        if (nt <= SW_LOC_MAX_TYPES && nf <= SW_LOC_MAX_FILES && fseek(fp, 32L*nt, SEEK_CUR) == 0) {
            result = 0;
            for (uint32_t f = 0; f < nf; ++f) {
                if (fread(row, 1, sizeof row, fp) != sizeof row) { result = -1; break; }
                if (SwLocReadU64(row) != SW_LOC_MOVIE_NAME || SwLocReadU64(row + 8) != SW_LOC_MOVIE_TYPE)
                    continue;
                if (result != 0 || SwLocReadU32(row + 56) != 16u ||
                    !SwLocKnownMovie(path, SwLocReadU64(row + 24), SwLocReadU32(row + 60), mode)) {
                    result = -1;
                    break;
                }
                result = 1;
            }
        }
    }
    fclose(fp);
    return result;
}

static void SwLocGuardNarration(const SwPatchCandidate* list, int count, SwLocTable* table,
                                SwLocLoadReport* report) {
    for (uint32_t k = 0; k < table->count; ++k) {
        if (table->entries[k].id != SW_LOC_INTRO_ID || table->entries[k].text[0] != 0) continue;
        for (int i = count-1; i >= 0; --i) {
            int rc = SwLocMovieInPatch(list[i].path, report->mode);
            if (rc == 1 && (i == 0 || list[i].index != list[i-1].index) &&
                (i + 1 == count || list[i].index != list[i+1].index)) return;
            if (rc != 0) break;
        }
        memmove(table->entries+k, table->entries+k+1, (table->count-k-1)*sizeof *table->entries);
        --table->count;
        if (report->curated_applied) --report->curated_applied;
        return;
    }
}

#endif
