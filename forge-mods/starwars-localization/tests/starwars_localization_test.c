/* Offline C11 unit & real-archive verification suite for starwars-localization. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "loc_table.h"

static int g_checks = 0;
static int g_failed = 0;

#define CHECK(cond, msg) do { \
    g_checks++; \
    if (!(cond)) { \
        fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, (msg)); \
        g_failed++; \
    } \
} while (0)

typedef struct KvPair {
    uint32_t id;
    const char* text;
} KvPair;

typedef struct SyntheticTableSpec {
    uint64_t name_hash;
    uint32_t language;
    const KvPair* pairs;
    uint32_t count;
} SyntheticTableSpec;

static int WriteSyntheticMultiTextPatch(const char* path, const SyntheticTableSpec* tables, uint32_t table_count) {
    FILE* fp = fopen(path, "wb");
    if (fp == NULL) return -1;

    uint8_t hdr[72];
    memset(hdr, 0, sizeof hdr);
    uint32_t magic = SW_LOC_ARCHIVE_MAGIC;
    uint32_t nt = 1;
    uint32_t nf = table_count;
    memcpy(hdr + 0, &magic, 4);
    memcpy(hdr + 4, &nt, 4);
    memcpy(hdr + 8, &nf, 4);
    fwrite(hdr, 1, sizeof hdr, fp);

    uint8_t type_desc[32];
    memset(type_desc, 0, sizeof type_desc);
    fwrite(type_desc, 1, sizeof type_desc, fp);

    if (table_count == 0) {
        fclose(fp);
        return 0;
    }

    uint8_t** blobs = (uint8_t**)calloc(table_count, sizeof(uint8_t*));
    uint32_t* sizes = (uint32_t*)calloc(table_count, sizeof(uint32_t));
    if (blobs == NULL || sizes == NULL) {
        free(blobs);
        free(sizes);
        fclose(fp);
        return -1;
    }

    for (uint32_t t = 0; t < table_count; t++) {
        size_t str_bytes = 0;
        for (uint32_t i = 0; i < tables[t].count; i++) str_bytes += strlen(tables[t].pairs[i].text) + 1u;
        uint32_t blob_size = 16u + 8u * tables[t].count + (uint32_t)str_bytes;
        uint8_t* blob = (uint8_t*)calloc(1, blob_size);
        if (blob == NULL) {
            for (uint32_t k = 0; k < t; k++) free(blobs[k]);
            free(blobs);
            free(sizes);
            fclose(fp);
            return -1;
        }
        uint32_t ver = 0x54584554u;
        uint32_t fmt = 1u;
        uint32_t cnt = tables[t].count;
        uint32_t lang = tables[t].language;
        memcpy(blob + 0, &ver, 4);
        memcpy(blob + 4, &fmt, 4);
        memcpy(blob + 8, &cnt, 4);
        memcpy(blob + 12, &lang, 4);

        uint32_t cur_off = 16u + 8u * cnt;
        for (uint32_t i = 0; i < cnt; i++) {
            memcpy(blob + 16u + 4u * i, &tables[t].pairs[i].id, 4);
            memcpy(blob + 16u + 4u * cnt + 4u * i, &cur_off, 4);
            size_t len = strlen(tables[t].pairs[i].text) + 1u;
            memcpy(blob + cur_off, tables[t].pairs[i].text, len);
            cur_off += (uint32_t)len;
        }
        blobs[t] = blob;
        sizes[t] = blob_size;
    }

    uint64_t cur_main_off = 72ULL + 32ULL + 80ULL * (uint64_t)table_count;
    for (uint32_t t = 0; t < table_count; t++) {
        uint8_t row[80];
        memset(row, 0, sizeof row);
        uint64_t name_h = tables[t].name_hash;
        uint64_t type_h = SW_LOC_TEXT_TYPE;
        memcpy(row + 0, &name_h, 8);
        memcpy(row + 8, &type_h, 8);
        memcpy(row + 16, &cur_main_off, 8);
        memcpy(row + 56, &sizes[t], 4);
        fwrite(row, 1, sizeof row, fp);
        cur_main_off += (uint64_t)sizes[t];
    }

    for (uint32_t t = 0; t < table_count; t++) {
        fwrite(blobs[t], 1, sizes[t], fp);
        free(blobs[t]);
    }
    free(blobs);
    free(sizes);
    fclose(fp);
    return 0;
}

static int WriteSyntheticTextPatch(const char* path, const KvPair* pairs, uint32_t count, int include_us_text) {
    if (!include_us_text) {
        return WriteSyntheticMultiTextPatch(path, NULL, 0u);
    }
    SyntheticTableSpec spec = { SW_LOC_US_TEXT_NAME, SW_LOC_US_LANG_ID, pairs, count };
    return WriteSyntheticMultiTextPatch(path, &spec, 1u);
}

static size_t BodyLengthWithoutVanillaTag(const char* s) {
    if (s == NULL) return 0u;
    size_t len = strlen(s);
    const char* rep = strstr(s, " (Replaces ");
    if (rep != NULL && strchr(rep, ')') != NULL) {
        size_t pos = (size_t)(rep - s);
        if (pos < len) len = pos;
    }
    const char* van = strstr(s, " [Vanilla: ");
    if (van != NULL && strchr(van, ']') != NULL) {
        size_t pos = (size_t)(van - s);
        if (pos < len) len = pos;
    }
    return len;
}

/* These English tables use named # tokens. Percentage prose and timed
 * subtitles are common, but printf arguments and positional fields are not. */
static int HasFormatArgument(const char* s) {
    for (; *s; ++s) {
        const char* p = s + 1;
        if (*s == '{' && isdigit((unsigned char)*p)) {
            p += strspn(p, "0123456789");
            if (*p == '}') return 1;
        }
        if (*s != '%') continue;
        if (*p == '%') { ++s; continue; }
        p += strspn(p, "-+#0.123456789*$hljztL");
        if (*p && strchr("diuoxXfFeEgGaAcspn", *p)) return 1;
    }
    return 0;
}

static int HasFactionLeakEx(const char* s, int strict_curated) {
    static const char* terms[] = {"helldiver", "super earth", "automaton", "terminid", "illuminate", "federation", "light of democracy"};
    size_t count = strict_curated ? (sizeof terms / sizeof *terms) : 5u;
    size_t end = BodyLengthWithoutVanillaTag(s);
    for (size_t i = 0; i < end; ++i) {
        if (i && isalnum((unsigned char)s[i-1])) continue;
        for (size_t j = 0; j < count; ++j) {
            size_t n = strlen(terms[j]);
            if (i+n > end || _strnicmp(s+i, terms[j], n)) continue;
            if (i+n < end && tolower((unsigned char)s[i+n]) == 's') ++n;
            if (i+n == end || !isalnum((unsigned char)s[i+n])) return 1;
        }
    }
    return 0;
}

static int HasFactionLeak(const char* s) { return HasFactionLeakEx(s, 1); }

static int HasStandaloneSeafLeak(const char* s) {
    if (s == NULL) return 0;
    size_t limit = BodyLengthWithoutVanillaTag(s);
    for (size_t idx = 0u; idx < limit; idx++) {
        const char* p = s + idx;
        if ((idx == 0u || !isalnum((unsigned char)p[-1])) &&
            idx + 4u <= limit &&
            tolower((unsigned char)p[0]) == 's' &&
            tolower((unsigned char)p[1]) == 'e' &&
            tolower((unsigned char)p[2]) == 'a' &&
            tolower((unsigned char)p[3]) == 'f' &&
            (idx + 4u == limit || !isalnum((unsigned char)p[4]))) {
            return 1;
        }
        if ((idx == 0u || !isalnum((unsigned char)p[-1])) &&
            idx + 7u <= limit &&
            tolower((unsigned char)p[0]) == 's' && p[1] == '.' &&
            tolower((unsigned char)p[2]) == 'e' && p[3] == '.' &&
            tolower((unsigned char)p[4]) == 'a' && p[5] == '.' &&
            tolower((unsigned char)p[6]) == 'f' &&
            (idx + 7u == limit || !isalnum((unsigned char)p[7]))) {
            return 1;
        }
    }
    return 0;
}

static int HasStandaloneDssLeak(const char* s) {
    if (s == NULL) return 0;
    size_t limit = BodyLengthWithoutVanillaTag(s);
    for (size_t idx = 0u; idx < limit; idx++) {
        const char* p = s + idx;
        if ((idx == 0u || !isalnum((unsigned char)p[-1])) &&
            idx + 3u <= limit &&
            tolower((unsigned char)p[0]) == 'd' &&
            tolower((unsigned char)p[1]) == 's' &&
            tolower((unsigned char)p[2]) == 's' &&
            (idx + 3u == limit || !isalnum((unsigned char)p[3]))) {
            return 1;
        }
    }
    if (SwLocContainsCI(s, "democracy space station")) return 1;
    return 0;
}

static void TestFilenameParsing(void) {
    CHECK(SwLocParsePatchFilename("9ba626afa44a3aa3.patch_0") == 0, "patch_0 valid");
    CHECK(SwLocParsePatchFilename("9ba626afa44a3aa3.patch_71") == 71, "patch_71 valid");
    CHECK(SwLocParsePatchFilename("9BA626AFA44A3AA3.PATCH_39") == 39, "case-insensitive valid");
    CHECK(SwLocParsePatchFilename("9ba626afa44a3aa3.patch_71.stream") == -1, ".stream rejected");
    CHECK(SwLocParsePatchFilename("9ba626afa44a3aa3.patch_71.gpu_resources") == -1, ".gpu_resources rejected");
    CHECK(SwLocParsePatchFilename("9ba626afa44a3aa3.patch_71.bak") == -1, ".bak rejected");
    CHECK(SwLocParsePatchFilename("9ba626afa44a3aa3.patch_") == -1, "empty index rejected");
    CHECK(SwLocParsePatchFilename("otherhash.patch_0") == -1, "other archive rejected");
}

static void TestWalkerTitles(const SwLocTable* tbl, int empire) {
    /* Model code, all-caps stratagem title and mixed-case interaction label. */
    const KvPair titles[] = {
        { 0xA5BA4702u, "AT-TE" }, { 0x5C08ACECu, "HEAVY WALKER" }, { 0x0AF4407Cu, "Heavy Walker" },
        { 0x251F0488u, "AT-TE" }, { 0xBEC9DDD0u, "SCOUT WALKER" }, { 0x2BCEAC30u, "Scout Walker" },
        { 0x297D3AE2u, NULL }, { 0x318A2CE1u, NULL }, { 0xDA54CCA2u, NULL },
        { 0x60AE1179u, NULL }, { 0x52A77F81u, NULL }, { 0x896FC827u, NULL },
    };
    for (size_t i = 0; i < sizeof titles / sizeof titles[0]; ++i) {
        const char* expected = empire ? "AT-ST" : titles[i].text;
        const char* actual = SwLocLookup(tbl, titles[i].id);
        CHECK(expected ? actual && !strcmp(actual, expected) : !actual, "mode-specific walker title");
    }
    const uint32_t descriptions[] = {0xB7EA95AFu, 0x4A31736Du, 0x6D9D6876u, 0x3A956C28u};
    for (size_t i = 0; i < sizeof descriptions / sizeof descriptions[0]; ++i) {
        const char* text = SwLocLookup(tbl, descriptions[i]);
        if (empire) {
            CHECK(text && strstr(text, "AT-ST") && strstr(text, "[Vanilla: EXO-") &&
                  !SwLocContainsCI(text, "heavy walker"), "Imperial variant retains vanilla reference");
        } else {
            CHECK(i < 2 ? text && strstr(text, "AT-TE") : !text, "Republic descriptions unchanged");
        }
    }
}

static void TestFrvCounterparts(const SwLocTable* tbl, int empire) {
    /* The model code, picker and interaction prompt are distinct TEXT keys. */
    const KvPair titles[] = {
        { 0x425BAB6Au, empire ? "TX-225" : "TX-130" },
        { 0xA92C6437u, empire ? "TX-225" : "TX-130" },
        { 0xBFE31AB7u, empire ? "TX-225" : "TX-130" },
        { 0x0BBA93E8u, empire ? "ASSAULT TANK" : "GUNNER TANK" },
        { 0x79ADF0ABu, empire ? "ASSAULT TANK" : "GUNNER TANK" },
        { 0x7EA8A210u, empire ? "ASSAULT TANK" : "GUNNER TANK" },
        { 0xEB49FBC1u, empire ? "CARGO TANK" : "SUPPLY TANK" },
        { 0xE2EB2F93u, empire ? "Cargo Tank" : "Supply Tank" },
        { 0x2FAC2673u, "FLAME TANK" }, { 0xF3DC6DF1u, "Flame Tank" },
        { 0x2904703Au, empire ? "TIE DIOXIS GAS STRIKE" : "LAAT/i GAS STRIKE" },
        { 0x6E1A76ABu, empire ? "TIE DIOXIS GAS STRIKE" : "LAAT/i GAS STRIKE" },
        { 0xC0E55784u, empire ? "TIE STRAFE" : "ARC-170 STRAFE" },
        { 0x06727790u, empire ? "Rebel Drop Detected" : "Droid Drop Detected" },
        { 0xA45A33A5u, empire ? "Imperial Command" : "Republic Command" },
    };
    for (size_t i = 0; i < sizeof titles / sizeof titles[0]; i++) {
        const char* text = SwLocLookup(tbl, titles[i].id);
        CHECK(text && !strcmp(text, titles[i].text), titles[i].text);
    }
    const uint32_t uncited[] = {
        0x08B20119u, 0x17B118A4u, 0x29404B7Du, 0x471EACF0u,
        0x9DD4641Bu, 0xCCF2822Au, 0xF5796C70u
    };
    for (size_t i = 0; i < sizeof uncited / sizeof uncited[0]; i++) {
        const char* text = SwLocLookup(tbl, uncited[i]);
        CHECK(text && !strstr(text, "(Replaces ") && !strstr(text, "[Vanilla: "), "unchanged utility");
    }
    /* Build25480438 SDK20 distinguishes the Gunner, Supply and Incinerator FRVs. */
    const KvPair expected[] = {
        { 0x134400AFu, "(Replaces Medical Supplies)" },
        { 0xA411751Du, "(Replaces Mobile Comms Relay)" },
        { 0xE6BF383Fu, "(Replaces LIFT-860 Hover Pack)" },
        { 0x783B259Bu, "(Replaces Stamina Enhancement)" },
        { 0x7B30E178u, "(Replaces EAT-17 Expendable Anti-Tank)" },
        { 0xB72CF56Fu, "(Replaces Eagle Air-to-Air Missiles)" },
        { 0x07C64326u, "(Replaces M-102 Gunner FRV)" },
        { 0xD3A0BC9Cu, "(Replaces M-104 Incinerator FRV)" },
        { 0xD44D6BAFu, "(Replaces M-103 Supply FRV)" },
    };
    for (size_t i = 0; i < sizeof expected / sizeof expected[0]; i++) {
        const char* text = SwLocLookup(tbl, expected[i].id);
        CHECK(text != NULL && strstr(text, expected[i].text) != NULL, expected[i].text);
    }
}

/* This is a fixture check for the decimal markers used by these tables.
 * Parse centiseconds directly so locale and floating point do not change
 * whether two segments meet at the same instant. */
static int CaptionTime(const char** cursor) {
    const char* p = *cursor;
    if (*p < '0' || *p > '9') return -1;
    int seconds = 0;
    while (*p >= '0' && *p <= '9') {
        if (seconds > 9999) return -1;
        seconds = seconds * 10 + (*p++ - '0');
    }
    if (p[0] != '.' || p[1] < '0' || p[1] > '9' || p[2] < '0' || p[2] > '9') return -1;
    *cursor = p + 3;
    return seconds * 100 + 10 * (p[1] - '0') + (p[2] - '0');
}

static int CaptionSegments(const char* p) {
    int count = 0, previous_end = 0;
    if (!p || !*p) return -1;
    while (*p) {
        if (*p++ != '{') return -1;
        int start = CaptionTime(&p);
        if (start < previous_end || p[0] != '-' || p[1] != '>') return -1;
        p += 2;
        int stop = CaptionTime(&p);
        if (stop <= start || *p++ != '}') return -1;
        int visible = 0;
        while (*p && *p != '{') {
            if (*p == '}') return -1;
            if ((unsigned char)*p > 32) visible = 1;
            ++p;
        }
        if (!visible) return -1;
        previous_end = stop;
        ++count;
    }
    return count;
}

static void TestCaptionMarkers(void) {
    CHECK(CaptionSegments("{0.00->1.10}a{1.10->2.05}b") == 2, "touching intervals");
    CHECK(CaptionSegments("{0.00->1.10}a {1.11->2.05}b") == 2, "deliberate silence");
    const char* bad[] = { "", "plain", "{0.00->1.00}", "{0.00->1.00}  ", "{1.00->1.00}a",
        "{0.00->1.30}a{1.29->3.00}b", "{0.00->1.00}a{", "{0.00->1.00}a{1.00->",
        "{0.0->2.00}b", "{0.01->4.0}a", "{0.00->1.00}a}", "{0.00->1.00}a{1.00->2.00} " };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; ++i)
        CHECK(CaptionSegments(bad[i]) == -1, "invalid caption rejected");
    const SwCuratedOverride* tables[] = { kSwClonesCuratedOverrides, kSwEmpireCuratedOverrides };
    const size_t lengths[] = { SW_CLONES_CURATED_COUNT, SW_EMPIRE_CURATED_COUNT };
    for (int empire = 0; empire <= 1; ++empire) {
        int entries = 0, segments = 0;
        for (size_t i = 0; i < lengths[empire]; ++i) {
            const char* value = tables[empire][i].text;
            if (!strstr(value, "->")) continue;
            CHECK(!SwLocContainsCI(value, "liberty") && !SwLocContainsCI(value, "democra") &&
                  !SwLocContainsCI(value, "super earth") && !SwLocContainsCI(value, "freedom") &&
                  !SwLocContainsCI(value, "SEAF") && !SwLocContainsCI(value, "S-E-A-F") &&
                  !SwLocContainsCI(value, "Super Ea"),
                  "curated dialogue contains no Super Earth slogans");
            int n = CaptionSegments(value);
            CHECK(n > 0, "caption contains ordered non-empty ranges");
            ++entries;
            segments += n;
        }
        CHECK(entries == (empire ? 894 : 879), "timed dialogue entry coverage");
        CHECK(segments == (empire ? 1006 : 965), "complete caption segment coverage");
    }
}

/* A description must not cite the title this same table already shows for it. */
static uint32_t CountCitations(const SwCuratedOverride* rows, uint32_t count, const char* mode) {
    uint32_t citations = 0u;
    for (uint32_t i = 0; i < count; i++) {
        const char* cite = strstr(rows[i].text, " (Replaces ");
        if (!cite) cite = strstr(rows[i].text, " [Vanilla: ");
        if (!cite) continue;
        const char* end = strrchr(cite, cite[1] == '(' ? ')' : ']');
        CHECK(end && end > cite + 11, "complete counterpart tag");
        if (!end) continue;
        citations++;
        cite += 11;
        for (uint32_t j = 0; j < count; j++) {
            CHECK(strlen(rows[j].text) != (size_t)(end - cite) || _strnicmp(rows[j].text, cite, (size_t)(end - cite)) != 0, mode);
        }
    }
    return citations;
}

static void TestCuratedTablesInvariants(void) {
    CHECK(HasFormatArgument("%s") && HasFormatArgument("%d") && HasFormatArgument("%u")
          && HasFormatArgument("%.1f") && HasFormatArgument("{0}"), "format argument controls");
    CHECK(!HasFormatArgument("{0.00->3.51}#V_ONE% less, 1.2% survival, 100%%"), "literal percentage and cue times");
    CHECK(HasFactionLeak("AUTOMATONS!") && HasFactionLeak("Super Earth") &&
          HasFactionLeak("Federation") && HasFactionLeak("the light of Democracy") &&
          !HasFactionLeak("Flag (Replaces Super Earth Flag)"), "faction and counterpart controls");
    CHECK(CountCitations(kSwEmpireCuratedOverrides, SW_EMPIRE_CURATED_COUNT, "Empire description cites its own title") == 78u,
        "Empire keeps every citation of a renamed counterpart");
    CHECK(CountCitations(kSwClonesCuratedOverrides, SW_CLONES_CURATED_COUNT, "Clones description cites its own title") == 33u,
        "Clones keeps every citation of a renamed counterpart");
    CHECK(SW_EMPIRE_CURATED_COUNT >= 100u, "Empire curated table covers DSS, TIE, E-Web, boosters, and Hellbombs");
    CHECK(SW_CLONES_CURATED_COUNT >= 20u, "Clones curated table covers Gonk Droid Hellbomb, boosters, walkers, and FRV");

    for (uint32_t i = 0; i < SW_EMPIRE_CURATED_COUNT; i++) {
        if (i > 0) {
            CHECK(kSwEmpireCuratedOverrides[i].id > kSwEmpireCuratedOverrides[i - 1].id,
                "kSwEmpireCuratedOverrides strictly sorted ascending");
        }
        CHECK(kSwEmpireCuratedOverrides[i].id != SW_LOC_WARBOND_LOCKED_ID, "Empire curated never touches WARBOND LOCKED");
        CHECK(!SwLocContainsCI(kSwEmpireCuratedOverrides[i].text, "forge credit"), "Empire curated never touches Forge Credits");
        CHECK(!HasStandaloneSeafLeak(kSwEmpireCuratedOverrides[i].text), "Empire curated has 0 SEAF leaks");
        CHECK(*kSwEmpireCuratedOverrides[i].text || kSwEmpireCuratedOverrides[i].id == SW_LOC_INTRO_ID,
              "only the verified intro may suppress Empire text");
        CHECK(!HasFactionLeak(kSwEmpireCuratedOverrides[i].text), "Empire curated faction names");
        CHECK(!HasFormatArgument(kSwEmpireCuratedOverrides[i].text), "Empire curated format arguments");
        CHECK(!HasStandaloneDssLeak(kSwEmpireCuratedOverrides[i].text), "Empire curated has 0 DSS / Democracy Space Station leaks");
    }

    for (uint32_t i = 0; i < SW_CLONES_CURATED_COUNT; i++) {
        if (i > 0) {
            CHECK(kSwClonesCuratedOverrides[i].id > kSwClonesCuratedOverrides[i - 1].id,
                "kSwClonesCuratedOverrides strictly sorted ascending");
        }
        CHECK(kSwClonesCuratedOverrides[i].id != SW_LOC_WARBOND_LOCKED_ID, "Clones curated never touches WARBOND LOCKED");
        CHECK(!SwLocContainsCI(kSwClonesCuratedOverrides[i].text, "forge credit"), "Clones curated never touches Forge Credits");
        CHECK(!HasStandaloneSeafLeak(kSwClonesCuratedOverrides[i].text), "Clones curated has 0 SEAF leaks");
        CHECK(*kSwClonesCuratedOverrides[i].text || kSwClonesCuratedOverrides[i].id == SW_LOC_INTRO_ID,
              "only the verified intro may suppress Clones text");
        CHECK(!HasFactionLeak(kSwClonesCuratedOverrides[i].text), "Clones curated faction names");
        CHECK(!HasFormatArgument(kSwClonesCuratedOverrides[i].text), "Clones curated format arguments");
    }
}

static void TestSyntheticWorkflows(const char* fixture_dir) {
    char p1[MAX_PATH], p2[MAX_PATH], p3[MAX_PATH];
    SwLocTable tbl;
    SwLocLoadReport rep;

    /* 1. Empty directory -> NO_PATCHES */
    CHECK(SwLocLoadFromDataDir(fixture_dir, &tbl, &rep) == 0, "empty dir succeeds");
    CHECK(rep.status == SW_LOC_NO_PATCHES && tbl.count == 0, "empty dir reports NO_PATCHES");
    SwLocFreeTable(&tbl);

    /* 2. Generic non-Star-Wars modpack patch alone -> ALREADY_TOPMOST (0 hooks) */
    const KvPair pack_ui[] = {
        { 100u, "K-2SO" },
        { 200u, "Imperial Artillery: Explosive" },
        { 300u, "Super Credits" },
        { 400u, "Unchanged String" },
    };
    const KvPair pack_subs[] = {
        { 625181211u, "{0.00->1.83}Imperial Army backup en route to your position." },
        { 700u, "Super Credits Cache" },
    };
    const SyntheticTableSpec pack_specs[2] = {
        { SW_LOC_US_TEXT_NAME, SW_LOC_US_LANG_ID, pack_ui, 4u },
        { 0x1C978E745545D8AEULL, SW_LOC_US_LANG_ID, pack_subs, 2u },
    };
    snprintf(p1, sizeof p1, "%s\\9ba626afa44a3aa3.patch_39", fixture_dir);
    CHECK(WriteSyntheticMultiTextPatch(p1, pack_specs, 2u) == 0, "wrote multi-table pack patch_39");

    CHECK(SwLocLoadFromDataDir(fixture_dir, &tbl, &rep) == 0, "unclobbered scan succeeds");
    CHECK(rep.status == SW_LOC_ALREADY_TOPMOST && tbl.count == 0, "generic unclobbered pack needs 0 hooks");
    SwLocFreeTable(&tbl);

    /* 3. Non-TEXT patch_50 above patch_39 -> still ALREADY_TOPMOST */
    snprintf(p2, sizeof p2, "%s\\9ba626afa44a3aa3.patch_50", fixture_dir);
    CHECK(WriteSyntheticTextPatch(p2, NULL, 0, 0) == 0, "wrote non-text patch_50");
    CHECK(SwLocLoadFromDataDir(fixture_dir, &tbl, &rep) == 0, "non-text above pack succeeds");
    CHECK(rep.status == SW_LOC_ALREADY_TOPMOST && rep.base_patch_index == 39, "skips non-text patch_50");
    SwLocFreeTable(&tbl);

    /* 4. Multi-table ForgeCredits staged LAST at patch_71 -> restores BOTH UI & Subtitle tables while preserving Forge Credits & WARBOND LOCKED! */
    const KvPair fc_ui[] = {
        { 100u, "B-27 Fortified Commando" },
        { 200u, "SEAF Artillery: Explosive" },
        { 300u, "Forge Credits" },
        { 400u, "Unchanged String" },
        { SW_LOC_WARBOND_LOCKED_ID, "WARBOND LOCKED" },
    };
    const KvPair fc_subs[] = {
        { 625181211u, "{0.00->1.83}SEAF backup en route to your position." },
        { 700u, "Forge Credits Cache" },
    };
    const SyntheticTableSpec fc_specs[2] = {
        { SW_LOC_US_TEXT_NAME, SW_LOC_US_LANG_ID, fc_ui, 5u },
        { 0x1C978E745545D8AEULL, SW_LOC_US_LANG_ID, fc_subs, 2u },
    };
    snprintf(p3, sizeof p3, "%s\\9ba626afa44a3aa3.patch_71", fixture_dir);
    CHECK(WriteSyntheticMultiTextPatch(p3, fc_specs, 2u) == 0, "wrote multi-table forge-credits patch_71");

    CHECK(SwLocLoadFromDataDir(fixture_dir, &tbl, &rep) == 0, "clobbered multi-table scan succeeds");
    CHECK(rep.status == SW_LOC_DIFF_LOADED, "detects multi-table forge-credits clobber");
    CHECK(rep.base_patch_index == 71 && rep.pack_patch_index == 39, "resolved exact patch indices 71 & 39");
    CHECK(rep.diff_count == 3u && rep.preserved_forge_credits == 2u, "3 Star Wars diffs across 2 tables + 2 Forge Credits preserved");
    CHECK(SwLocLookup(&tbl, 100u) != NULL && strcmp(SwLocLookup(&tbl, 100u), "K-2SO") == 0, "100 -> K-2SO");
    CHECK(SwLocLookup(&tbl, 200u) != NULL && strcmp(SwLocLookup(&tbl, 200u), "Imperial Artillery: Explosive") == 0, "200 -> Imperial Artillery: Explosive");
    CHECK(SwLocLookup(&tbl, 625181211u) != NULL && strcmp(SwLocLookup(&tbl, 625181211u), "{0.00->1.83}Imperial Army backup en route to your position.") == 0, "625181211 subtitle restored");
    CHECK(SwLocLookup(&tbl, 300u) == NULL, "300 Forge Credits NOT overridden");
    CHECK(SwLocLookup(&tbl, 700u) == NULL, "700 Forge Credits Cache NOT overridden");
    CHECK(SwLocLookup(&tbl, SW_LOC_WARBOND_LOCKED_ID) == NULL, "WARBOND LOCKED NOT overridden");
    CHECK(SwLocLookup(&tbl, 400u) == NULL, "400 unchanged string omitted");
    SwLocFreeTable(&tbl);

    /* 5. Cross-table Forge Credits collision: ID 300 protected in UI baseline must NOT be overridden by Subtitle pack table! */
    const KvPair pack_subs_collision[] = {
        { 300u, "Sneaky Cross-Table Override" },
        { 625181211u, "{0.00->1.83}Imperial Army backup en route to your position." },
        { 700u, "Super Credits Cache" },
    };
    const SyntheticTableSpec pack_collision_specs[2] = {
        { SW_LOC_US_TEXT_NAME, SW_LOC_US_LANG_ID, pack_ui, 4u },
        { 0x1C978E745545D8AEULL, SW_LOC_US_LANG_ID, pack_subs_collision, 3u },
    };
    CHECK(WriteSyntheticMultiTextPatch(p1, pack_collision_specs, 2u) == 0, "wrote cross-table collision pack patch_39");
    CHECK(SwLocLoadFromDataDir(fixture_dir, &tbl, &rep) == 0, "cross-table collision scan succeeds");
    CHECK(SwLocLookup(&tbl, 300u) == NULL, "300 Forge Credits protected globally across all tables");
    CHECK(rep.preserved_forge_credits == 3u, "both UI and cross-table Subtitle attempts counted as preserved");
    SwLocFreeTable(&tbl);

    /* 6. Multilingual archive with 70 non-US TEXT resources before 2 US TEXT resources -> keeps both US tables! */
    char p_multi[MAX_PATH], p_over[MAX_PATH];
    snprintf(p_multi, sizeof p_multi, "%s\\multilang_archive.patch_0", fixture_dir);
    SyntheticTableSpec multi_specs[72];
    const KvPair non_us_kv[] = { { 900u, "Bonjour" } };
    for (uint32_t i = 0; i < 70u; i++) {
        multi_specs[i].name_hash = 0x2000000000000000ULL + i;
        multi_specs[i].language = 0xDEADBEEFu + i;
        multi_specs[i].pairs = non_us_kv;
        multi_specs[i].count = 1u;
    }
    multi_specs[70] = pack_specs[0];
    multi_specs[71] = pack_specs[1];
    CHECK(WriteSyntheticMultiTextPatch(p_multi, multi_specs, 72u) == 0, "wrote 72-table multilingual archive");
    SwRawTextSet multi_set;
    memset(&multi_set, 0, sizeof multi_set);
    CHECK(SwLocReadAllUsTextsFromPatch(p_multi, &multi_set) == 1 && multi_set.count == 2u,
        "70 preceding non-US tables do not truncate trailing US tables");
    SwLocFreeSet(&multi_set);
    DeleteFileA(p_multi);

    /* 7. > SW_LOC_MAX_US_TABLES (65 US tables) fails closed (-1) instead of silently truncating */
    snprintf(p_over, sizeof p_over, "%s\\overflow_us.patch_0", fixture_dir);
    SyntheticTableSpec over_specs[SW_LOC_MAX_US_TABLES + 1u];
    for (uint32_t i = 0; i < SW_LOC_MAX_US_TABLES + 1u; i++) {
        over_specs[i].name_hash = 0x3000000000000000ULL + i;
        over_specs[i].language = SW_LOC_US_LANG_ID;
        over_specs[i].pairs = pack_subs;
        over_specs[i].count = 2u;
    }
    CHECK(WriteSyntheticMultiTextPatch(p_over, over_specs, SW_LOC_MAX_US_TABLES + 1u) == 0, "wrote 65-US-table overflow archive");
    SwRawTextSet over_set;
    memset(&over_set, 0, sizeof over_set);
    CHECK(SwLocReadAllUsTextsFromPatch(p_over, &over_set) == -1 && over_set.count == 0u,
        ">64 US tables fails closed with -1 instead of silently truncating");
    DeleteFileA(p_over);

    /* 8. Remove pack patch_39 (Regular mode with ForgeCredits only) -> VANILLA_ONLY */
    DeleteFileA(p1);
    CHECK(SwLocLoadFromDataDir(fixture_dir, &tbl, &rep) == 0, "vanilla+fc scan succeeds");
    CHECK(rep.status == SW_LOC_VANILLA_ONLY && tbl.count == 0, "Regular mode with ForgeCredits installs 0 hooks");
    CHECK(!SwLocLookup(&tbl, 0x5C08ACECu) && !SwLocLookup(&tbl, 0x0AF4407Cu), "regular walker labels untouched");
    SwLocFreeTable(&tbl);
    DeleteFileA(p2);
    DeleteFileA(p3);
}

/* Pin the full current text and marker sequence. Actual synchronization must
 * still be checked against the selected recording in a running client. */
static void TestTrooperCaptions(const SwLocTable* table, int empire) {
    static const struct { uint32_t id; const char* republic; const char* imperial; } variants[] = {
        {0x04689029u, "{0.03->3.81}Smells like victory to me.",
                      "{0.03->3.81}Smells like Imperial order to me."},
        {0x1A4FEBBDu, "{0.06->3.05}Stars above, here we go again...",
                      "{0.06->3.05}By the Emperor, here we go again..."},
        {0x1C7F8AEBu, "{0.00->0.56}Trooper. {1.19->2.37}Hail the Republic.",
                      "{0.00->0.56}Commander.{1.19->2.37}Hail Imperial order."},
        {0x231970D9u, "{0.01->3.14}Here's your payback! Keep the change!",
                      "{0.01->3.14}Price of Imperial order! Keep the change!"},
        {0x2E5068ADu, "{0.28->2.91}Stars above - a Clone Trooper!",
                      "{0.28->2.91}By the Emperor, a Commander!"},
        {0x36284E46u, "{0.00->2.51}Those who fall for the Republic {2.96->5.37}will never be forgotten.",
                      "{0.00->2.51}Those who sacrifice for Imperial glory {2.96->5.37}live forever in our memory."},
        {0x3DE10503u, "{0.02->3.24}FOR THE REPUBLIC!", "{0.02->3.24}FOR THE EMPIRE!"},
        {0x4BE8DFFFu, "{0.00->2.40}Who holds the line? The clones!",
                      "{0.00->2.40}Who holds the line? The Empire!"},
        {0x5AE9F960u, "{0.01->3.57}FOR THE REPUBLIC!", "{0.01->3.57}FOR THE EMPIRE!"},
        {0x732E41FAu, "{0.00->4.57}FOR THE REPUBLIC!", "{0.00->4.57}FOR THE EMPIRE!"},
        {0xAE83A860u, "{0.02->2.42}FOR THE REPUBLIC!", "{0.02->2.42}FOR THE EMPIRE!"},
        {0xCFFF7ECBu, "{0.05->2.74}Who holds the line? The clones!",
                      "{0.05->2.74}Who holds the line? The Empire!"},
    };
    for (size_t i = 0; i < sizeof variants / sizeof variants[0]; ++i) {
        const char* actual = SwLocLookup(table, variants[i].id);
        CHECK(actual && !strcmp(actual, empire ? variants[i].imperial : variants[i].republic),
              "each faction keeps its own timed dialogue");
    }
    const char* sample = SwLocLookup(table, 0xB8D34847u);
    CHECK(sample && !strcmp(sample, empire ?
          "{0.00->4.15}This little piece of tech could make a big difference for the Empire." :
          "{0.00->4.15}This little piece of tech could make a big difference for the Republic."),
          "the long sample pickup cue uses the current faction");
    const char* distress = SwLocLookup(table, 0x4F9B681Bu);
    const char* alternate = SwLocLookup(table, 0x82875039u);
    const char* rally = SwLocLookup(table, 0x0108E2A7u);
    const char* split = SwLocLookup(table, 0x2A19C238u);
    CHECK(distress && !strcmp(distress, empire ?
          "{0.03->3.04}Troopers, get me out of here..." :
          "{0.03->3.04}Brothers, get me out of here..."), "long trooper distress cue");
    CHECK(alternate && !strcmp(alternate, empire ?
          "{0.00->2.19}Troopers, get me out of here..." :
          "{0.00->2.19}Brothers, get me out of here..."), "short trooper distress cue");
    CHECK(rally && !strcmp(rally, empire ? "{0.03->2.10}For the Empire!" :
          "{0.03->2.10}For the Republic!"), "faction rally cue");
    CHECK(split && !strcmp(split, empire ?
          "{0.00->0.32}You know {1.22->2.47}the Empire cares when you see one of these." :
          "{0.00->0.32}You know {1.22->2.47}the Republic cares when you see one of these."),
          "a faction name spanning two cues preserves the pause");
}

static void TestSpokenLines(const SwLocTable* table, int empire) {
    TestTrooperCaptions(table, empire);
    const char* replacement = SwLocLookup(table, 0x682C08BAu);
    CHECK(replacement && !strcmp(replacement, empire ?
          "{0.00->1.90}Trooper lost. Sending replacement." :
          "{0.00->1.90}Man down! Deploying reinforcements."), "Mission Control reports the selected voice line");
    CHECK(!SwLocLookup(table, 0xFB9AB8C5u), "KIA variants retain the original pack caption");
    static const struct { uint32_t id; int empire; const char* caption; } lines[] = {
        {0x8DF321D0u, 0, "{0.00->3.30}Use a Stratagem now to take care of those Geonosians. "
                           "{4.00->6.84}Just make sure you take a few steps back."},
        {0x55D8BE3Cu, 0, "{0.00->5.87}The Geonosians are attempting to convert our worlds into swarming hives of fascism. "
                           "{6.37->7.22}Will you let them? "
                           "{7.80->9.67}Or will you join the fight?"},
        {0x2607653Du, 0, "{0.00->5.11}Clone Troopers are willing to give their lives to protect our Republic. "
                           "{5.68->6.66}Clone Troopers. "
                           "{7.06->9.32}All heroes wear capes."},
        {0xCB61AB8Bu, 0, "{0.96->7.16}The Republic is proud to recommend New Republic Light, an official sponsor of the war effort."},
        {0x1169A8CFu, 0, "{0.00->6.20}If you've ever lost a loved one to the Geonosian scourge, remember, they would want you to seek "
                           "{6.20->6.95}retribution."},
        {0x1DDD7F11u, 0, "{0.00->6.23}The word of your Republic officer is law. Laws must not be broken."},
        {0xE8CDE0A4u, 0, "{0.00->5.45}Don't worry. Top Republic scientists have proven that Geonosians don't feel pain."},
        {0xD3FC827Eu, 0, "{0.00->2.55}Allied Venator cruiser has joined squadron."},
        {0xDDE42B81u, 0, "{0.00->2.62}Allied Venator cruiser has left squadron."},
        {0xF235FF82u, 0, "{0.00->2.63}Allied Venator cruiser coordinates received."},
        {0xC39E234Au, 0, "{0.00->1.95}Trooper needed on bridge."},
        {0x9C5FAE0Fu, 0, "{0.00->2.70}Grand Army extracted. Rest is up to you, Trooper."},
        {0x46FCE34Au, 0, "{0.00->5.30}Expect the unexpected, Trooper, and riddle it with bullets."},
        {0x522B355Cu, 0, "{0.05->7.46}Horrors lurk, Trooper. You are all that stand between them and our children."},
        {0x538F5558u, 0, "{0.04->8.14}The Void has changed this planet into something Separatist."},
        {0xD324619Eu, 0, "{0.05->4.14}The Void becomes full of Republic honor."},
        {0x4061613Bu, 0, "{0.03->5.73}Remember: There is no Enlightenment outside the Republic's light."},
        {0xA71B38FFu, 0, "{0.00->4.94}Remember, only a firm hand can support the weight of Republic honor."},
        {0xEB94FADCu, 0, "{0.00->4.75}Clone Troopers are heroes. Clone Troopers are the Republic."},
        {0x112D7E3Bu, 0, "{0.00->4.95}The Syndicate eat brains. Only monsters would eat brains."},
        {0x4DE71D76u, 1, "{0.00->2.95}The Rebel must be repelled from this planet."},
        {0x633047F2u, 1, "{0.00->3.31}The Rebel would plunge this planet into darkness.{3.69->5.22}They must be stopped!"},
        {0x8C7DAE27u, 1, "{0.00->0.56}Trooper. {1.15->2.23}Stomp any bugs lately?"},
        {0xB885C8DFu, 1, "{0.00->3.08}The Rebel will wish they had remained in exile."},
        {0xA1E8318Fu, 1, "{0.00->1.87}The Rebel must be stopped."},
        {0x1B07C37Fu, 1, "{0.00->0.93}A Commander!"},
        {0x083421BDu, 1, "{0.00->1.87}You inspire me, Commander!"},
        {0x261E3F03u, 1, "{0.00->1.53}All in good fun, eh, Commander?"},
        {0x69288F98u, 1, "{0.00->1.95}All in good fun, eh, Commander?"},
        {0x77FD28A1u, 1, "{0.00->3.11}What the--?! They took out a Commander!"},
        {0x961EC6D6u, 1, "{0.00->1.70}Great shot, Commander!"},
        {0xB2F736CCu, 1, "{0.00->2.28}I'd follow you into oblivion, Commander!"},
        {0xBE0095EEu, 1, "{0.00->1.79}Thank you for helping us, Commander."},
        {0xEA53BC77u, 1, "{0.00->1.94}It's an honor, Commander."},
        {0x7C469A75u, 1, "{0.00->1.87}Return the Rebel raiders to oblivion."},
        {0x7F1F0AE4u, 1, "{0.00->1.75}Rebel teleportation incoming!"},
        {0xCD1DCDEAu, 1, "{0.01->2.17}Rebel teleportation signature detected."},
        {0xF29192C0u, 1, "{0.00->2.65}Teleportation signature detected. Rebel raiders incoming."},
        {0xA3A17853u, 1, "{0.00->2.79}TIE-1 returns, locked and loaded."},
        {0x6126BE3Cu, 1, "{0.00->1.26}TIE strike back in the fight."},
        {0x1A73503Au, 1, "{0.00->2.06}The logistics involved in running the Death Star..."
                           "{2.06->3.70}I could think about it all day."},
        {0xB435750Du, 1, "{0.00->2.88}The Death Star is so large, it's run by ten shipmasters. "
                           "{3.28->4.09}Can you imagine?"},
        {0x2E7FE7E6u, 1, "{0.00->1.22}With the Death Star around, "
                           "{1.30->3.25}this planet will be ours in no time."},
        {0xF42D4623u, 1, "{0.00->3.83}The Imperial direction of the Death Star is an inspiration to behold. "
                           "{4.04->6.39}It is enough to bring a tear to the eye."},
        {0xE1E17B19u, 1, "{0.00->1.52}TIE strike back from the nest."},
        {0x0C5D377Au, 1, "{0.02->1.50}A TIE pilot never misses."},
        {0x05C38C49u, 1, "{0.08->4.92}So the Techno Union are back, after all those years of peaceful service to the Galactic Empire. "
                           "{5.76->9.66}And they'd rather die on the battlefield than live under the Empire? "
                           "{10.26->11.21}That's stupid."},
        {0x490C96ABu, 1, "{0.00->2.86}The Death Star, it's like a super, super Star Destroyer."},
        {0x211B3EA5u, 1, "{0.06->3.04}TIE-1, ready to unleash Imperial order on your command."},
        {0x218A257Bu, 1, "{0.01->3.96}Proton Bomb secured. Give the troopers space to work."},
        {0xF196A9A3u, 1, "{0.00->3.13}Proton Bomb secured. Give the troopers space to work."},
    };
    for (size_t i = 0; i < sizeof lines / sizeof lines[0]; ++i) {
        const char* text = SwLocLookup(table, lines[i].id);
        if (lines[i].empire == empire) {
            CHECK(text && !strcmp(text, lines[i].caption), "complete current speech caption and markers");
        } else {
            CHECK(!text, "other mode keeps its own dialogue");
        }
    }
}

static void TestGloomAndFleet(const SwLocTable* tbl, int empire) {
    char expected[256];
    snprintf(expected, sizeof expected, "Though the nearby <i=1>Gloom Base</i> provides logistical support, "
        "the spore cover on this planet is heavy enough to cause issues for all landing %s.\n"
        "Extraction times are increased by <i=1>20 seconds.</i>\n", empire ? "shuttles" : "gunships");
    const char* base = SwLocLookup(tbl, 0xB5BCE4F7u);
    const char* delay = SwLocLookup(tbl, 0xD3C60D9Fu);
    const char* fleet = SwLocLookup(tbl, 0x35BCC7BEu);
    CHECK(base && !strcmp(base, expected), "Gloom Base preserves both line breaks and the 20-second effect");
    if (empire) {
        CHECK(delay && !strcmp(delay, "Gloom particles interfere with landing shuttles, increasing extraction times by <i=1>20 seconds.</i>"),
              "Imperial shuttle delay");
        CHECK(fleet && strstr(fleet, "Death Star flight decks") && strstr(fleet, "TIE/ln Fighters"), "Imperial air cover");
    } else {
        CHECK(!delay, "Republic keeps the pack's short Gloom description");
        CHECK(fleet && strstr(fleet, "Republic Fleet flight decks") && strstr(fleet, "ARC-170 Fighters"), "Republic air cover");
    }
    CHECK(fleet && strstr(fleet, "24-hour rotating wing") && strstr(fleet, "halting enemy offensives for a short time.") &&
          !strstr(fleet, "DSS crews") && !strstr(fleet, "Eagle Fighters") && !strstr(fleet, "Reinforcement Budget"),
          "Fleet air cover uses the native effects");
}

static void TestCuratedClonesAndEmpireWorkflows(const char* fixture_dir) {
    char p_pack[MAX_PATH], p_fc[MAX_PATH];
    snprintf(p_pack, sizeof p_pack, "%s\\9ba626afa44a3aa3.patch_38", fixture_dir);
    snprintf(p_fc, sizeof p_fc, "%s\\9ba626afa44a3aa3.patch_99", fixture_dir);

    SwLocTable tbl;
    SwLocLoadReport rep;

    /* A. Clonedivers pack TOPMOST (no forge-credits above it) -> SW_LOC_CURATED_LOADED serves Overloaded Gonk Droid! */
    const KvPair clones_ui[] = {
        { SW_LOC_MODE_PROBE_ID, "Republic Artillery: Explosive" },
        { 0x0772BEDBu, "Proton Bomb" },
        { 0xEDC80AFCu, "PROTON BOMB" },
        { 0xC9B6BF68u, "The Proton Bomb is a tactical nuke." },
    };
    CHECK(WriteSyntheticTextPatch(p_pack, clones_ui, 4u, 1) == 0, "wrote Clonedivers topmost patch_38");
    CHECK(SwLocLoadFromDataDir(fixture_dir, &tbl, &rep) == 0, "Clonedivers topmost scan succeeds");
    CHECK(rep.status == SW_LOC_CURATED_LOADED && rep.mode == SW_LOC_MODE_CLONES, "Clonedivers topmost loads curated overrides");
    TestWalkerTitles(&tbl, 0);
    CHECK(rep.curated_applied == SW_CLONES_CURATED_COUNT - 1, "text-only Clones omits movie override");
    TestGloomAndFleet(&tbl, 0);
    CHECK(SwLocLookup(&tbl, 0xBBB4B0BEu) == NULL && SwLocLookup(&tbl, 0x1FD64E46u) == NULL,
          "Clones and Commandos slot 4 keep their own labels");
    const char* artillery = SwLocLookup(&tbl, 0x0DDB82A0u);
    CHECK(artillery && strstr(artillery, "(Replaces SEAF Artillery)") &&
          strstr(artillery, "Republic artillery"), "Clones type 28 description");
    const char* repeater = SwLocLookup(&tbl, 0x7B142870u);
    CHECK(repeater && strstr(repeater, "DC-15LE Heavy Repeater") &&
          strstr(repeater, "(Replaces MG-206 Heavy Machine Gun)"), "MG-206 description");
    TestFrvCounterparts(&tbl, rep.mode == SW_LOC_MODE_EMPIRE);
    CHECK(SwLocLookup(&tbl, 0x86864072u) != NULL &&
          strcmp(SwLocLookup(&tbl, 0x86864072u), "Coruscant is the capital of the Galactic Republic. Senators from thousands of worlds gather here, beneath the spires of the Jedi Temple.") == 0,
          "Clones selected text for 86864072");
    CHECK(SwLocLookup(&tbl, 0x06AA6D46u) != NULL &&
          strcmp(SwLocLookup(&tbl, 0x06AA6D46u), "A mounted flashlight that lights up your target while aiming.") == 0,
          "Clones selected text for 06AA6D46");
    CHECK(SwLocLookup(&tbl, 0x5390B762u) != NULL &&
          strcmp(SwLocLookup(&tbl, 0x5390B762u), "A flare that lights up the battlefield.") == 0,
          "Clones selected text for 5390B762");
    CHECK(SwLocLookup(&tbl, 0x5D5D9B77u) != NULL &&
          strcmp(SwLocLookup(&tbl, 0x5D5D9B77u), "A symbol of the Republic's Astral Promise that every star will one day shine on throngs of joyous voters.") == 0,
          "Clones selected text for 5D5D9B77");
    CHECK(SwLocLookup(&tbl, 0x4D998F8Eu) != NULL &&
          strcmp(SwLocLookup(&tbl, 0x4D998F8Eu), "The main ingredient in Republic liberation. (Replaces Super Earth Flag)") == 0,
          "Clones selected text for 4D998F8E");
    CHECK(SwLocLookup(&tbl, 0x82BA88ABu) != NULL &&
          strcmp(SwLocLookup(&tbl, 0x82BA88ABu), "Call in your Venator Star Destroyer to enable stratagems for a limited time. One use per mission. (Replaces Call In Super Destroyer)") == 0,
          "Clones selected text for 82BA88AB");
    TestSpokenLines(&tbl, rep.mode == SW_LOC_MODE_EMPIRE);
    const char* level = SwLocLookup(&tbl, 0x8D7B8ABCu);
    const char* cooldown = SwLocLookup(&tbl, 0xBF0A3EA6u);
    CHECK(level && !strcmp(level, "INVASION LEVEL"), "No unbound #LEVEL in the invasion panel");
    CHECK(cooldown && strstr(cooldown, "Republic Fleet") && strstr(cooldown, "AT-TE Walker") && strstr(cooldown, "-35%") && !strchr(cooldown, '#'),
        "Preserve the Fleet cooldown in Clones without #AMOUNT");
    CHECK(SwLocLookup(&tbl, 0x4A6BFA7Du) != NULL &&
          strcmp(SwLocLookup(&tbl, 0x4A6BFA7Du), "ENEMY RESISTANCE") == 0,
        "Clones resistance label has no unbound grade/percent placeholders");
    CHECK(SwLocLookup(&tbl, 0x01B7B0B4u) != NULL &&
          strstr(SwLocLookup(&tbl, 0x01B7B0B4u), "#V_ONE%") != NULL &&
          strstr(SwLocLookup(&tbl, 0x01B7B0B4u), "#AMOUNT") == NULL,
        "Clones ammo modifier preserves supported-build V_ONE substitution");
    CHECK(SwLocLookup(&tbl, 0x511801EFu) != NULL &&
          strstr(SwLocLookup(&tbl, 0x511801EFu), "#LOCATION_PRE#LOCATION#LOCATION_POST") != NULL,
        "Clones faction Operation order retains location qualification");
    CHECK(SwLocLookup(&tbl, 0x9101EF05u) != NULL &&
          strstr(SwLocLookup(&tbl, 0x9101EF05u), "#LOCATION_PRE#LOCATION#LOCATION_POST") != NULL,
        "Clones generic Operation order retains location qualification");
    CHECK(SwLocLookup(&tbl, SW_LOC_INTRO_ID) == NULL,
        "no Venator movie preserves normal recruitment narration");
    CHECK(SwLocLookup(&tbl, 0x0772BEDBu) != NULL && strcmp(SwLocLookup(&tbl, 0x0772BEDBu), "Overloaded Gonk Droid") == 0,
        "Clonedivers Hellbomb title overridden from Proton Bomb to Overloaded Gonk Droid");
    CHECK(SwLocLookup(&tbl, 0xEDC80AFCu) != NULL && strcmp(SwLocLookup(&tbl, 0xEDC80AFCu), "OVERLOADED GONK DROID") == 0,
        "Clonedivers HELLBOMB caps overridden to OVERLOADED GONK DROID");
    CHECK(SwLocLookup(&tbl, 0xC9B6BF68u) != NULL && strstr(SwLocLookup(&tbl, 0xC9B6BF68u), "[Vanilla: NUX-223 Hellbomb]") != NULL,
        "Clonedivers Hellbomb description carries [Vanilla: NUX-223 Hellbomb]");
    CHECK(SwLocLookup(&tbl, 0x83BAA715u) != NULL && strstr(SwLocLookup(&tbl, 0x83BAA715u), "B-100 Portable Hellbomb") != NULL,
        "Clonedivers Portable Proton Bomb carries vanilla B-100 reference");
    CHECK(SwLocLookup(&tbl, 0x7A343F36u) != NULL && strstr(SwLocLookup(&tbl, 0x7A343F36u), "Firebomb Hellpods") != NULL,
        "Clonedivers Firebomb Drop Pods carries vanilla Firebomb Hellpods reference");
    SwLocFreeTable(&tbl);

    /* B. Clonedivers pack CLOBBERED by forge-credits -> SW_LOC_DIFF_LOADED merges pack diffs + curated overrides! */
    const KvPair fc_base[] = {
        { SW_LOC_MODE_PROBE_ID, "SEAF Artillery: Explosive" },
        { 0x0772BEDBu, "Hellbomb" },
        { 0x300u, "Forge Credits" },
        { SW_LOC_WARBOND_LOCKED_ID, "WARBOND LOCKED" },
    };
    CHECK(WriteSyntheticTextPatch(p_fc, fc_base, 4u, 1) == 0, "wrote forge-credits patch_99 above Clones");
    CHECK(SwLocLoadFromDataDir(fixture_dir, &tbl, &rep) == 0, "Clonedivers clobbered scan succeeds");
    CHECK(rep.status == SW_LOC_DIFF_LOADED && rep.mode == SW_LOC_MODE_CLONES, "Clonedivers clobbered loads diff + curated");
    TestWalkerTitles(&tbl, 0);
    TestTrooperCaptions(&tbl, 0);
    CHECK(SwLocLookup(&tbl, SW_LOC_MODE_PROBE_ID) != NULL &&
          strcmp(SwLocLookup(&tbl, SW_LOC_MODE_PROBE_ID), "Republic Artillery: Explosive") == 0,
          "Clones pack diff restored alongside curated overrides");
    CHECK(SwLocLookup(&tbl, 0x0772BEDBu) != NULL &&
          strcmp(SwLocLookup(&tbl, 0x0772BEDBu), "Overloaded Gonk Droid") == 0,
          "Curated Overloaded Gonk Droid beats pack Proton Bomb in two-pointer merge");
    CHECK(SwLocLookup(&tbl, 0x300u) == NULL && SwLocLookup(&tbl, SW_LOC_WARBOND_LOCKED_ID) == NULL,
          "Forge Credits & WARBOND LOCKED remain protected");
    SwLocFreeTable(&tbl);

    /* C. EmpireDivers pack CLOBBERED by forge-credits -> Death Star, TIE descriptions, E-Web, and [Vanilla: NUX-223 Hellbomb]! */
    const KvPair empire_ui[] = {
        { SW_LOC_MODE_PROBE_ID, "Imperial Artillery: Explosive" },
        { 0x0772BEDBu, "Proton Bomb" },
        { 0x130F2257u, "DEMOCRACY SPACE STATION" },
        { 0x19573AB4u, "EAGLE STORM" },
    };
    /* Numeric aliases have the same priority regardless of directory order. */
    char tied[MAX_PATH];
    snprintf(tied, sizeof tied, "%s\\9ba626afa44a3aa3.patch_038", fixture_dir);
    CHECK(WriteSyntheticTextPatch(tied, empire_ui, 4u, 1) == 0, "wrote competing Empire table at Clones priority");
    CHECK(SwLocLoadFromDataDir(fixture_dir, &tbl, &rep) == -1 && rep.status == SW_LOC_ERROR &&
          tbl.count == 0, "ambiguous pack below Forge Credits leaves ordinary speech alone");
    SwLocFreeTable(&tbl);
    CHECK(DeleteFileA(p_fc), "removed credits overlay for topmost tie");
    CHECK(SwLocLoadFromDataDir(fixture_dir, &tbl, &rep) == -1 && rep.status == SW_LOC_ERROR &&
          tbl.count == 0, "ambiguous topmost TEXT selects neither mode");
    SwLocFreeTable(&tbl);
    CHECK(WriteSyntheticTextPatch(tied, NULL, 0, 0) == 0, "replaced conflicting table with unrelated archive");
    CHECK(SwLocLoadFromDataDir(fixture_dir, &tbl, &rep) == 0 && rep.mode == SW_LOC_MODE_CLONES &&
          !SwLocLookup(&tbl, SW_LOC_INTRO_ID), "unrelated tie allows normal Clones dialogue without movie suppression");
    SwLocFreeTable(&tbl);
    CHECK(DeleteFileA(tied) && WriteSyntheticTextPatch(p_fc, fc_base, 4u, 1) == 0, "restored credits overlay");
    /* A newer provider below Forge Credits may be missing, damaged or
     * valid. Do not resurrect old Clones dialogue on an unreadable winner. */
    char newer[MAX_PATH];
    snprintf(newer, sizeof newer, "%s\\9ba626afa44a3aa3.patch_80", fixture_dir);
    CHECK(WriteSyntheticTextPatch(newer, NULL, 0, 0) == 0, "wrote unrelated patch");
    CHECK(SwLocLoadFromDataDir(fixture_dir, &tbl, &rep) == 0 && rep.pack_patch_index == 38 &&
          rep.mode == SW_LOC_MODE_CLONES, "absent table still falls through to the current pack");
    SwLocFreeTable(&tbl);

    CHECK(WriteSyntheticTextPatch(newer, empire_ui, 4u, 1) == 0, "wrote newer Empire provider");
    FILE* broken = fopen(newer, "r+b");
    CHECK(broken != NULL, "can damage synthetic TEXT extent");
    if (broken) {
        const uint32_t invalid_size = 8;
        CHECK(fseek(broken, 72 + 32 + 56, SEEK_SET) == 0 &&
              fwrite(&invalid_size, sizeof invalid_size, 1, broken) == 1, "truncated winning TEXT row");
        fclose(broken);
    }
    CHECK(SwLocLoadFromDataDir(fixture_dir, &tbl, &rep) == -1 && rep.status == SW_LOC_ERROR,
          "unreadable winner under Forge Credits blocks the stale pack");
    CHECK(!SwLocLookup(&tbl, 0x682C08BAu), "no stale radio caption on failure");
    CHECK(!SwLocLookup(&tbl, SW_LOC_MODE_PROBE_ID) && tbl.count == 0, "no stale mode text on failure");
    SwLocFreeTable(&tbl);

    CHECK(WriteSyntheticTextPatch(newer, empire_ui, 4u, 1) == 0, "restored newer Empire provider");
    CHECK(SwLocLoadFromDataDir(fixture_dir, &tbl, &rep) == 0 && rep.pack_patch_index == 80 &&
          rep.mode == SW_LOC_MODE_EMPIRE && !SwLocLookup(&tbl, SW_LOC_WARBOND_LOCKED_ID),
          "repaired Empire pack wins without replacing the protected page text");
    const char* recovered = SwLocLookup(&tbl, 0x682C08BAu);
    CHECK(recovered && !strcmp(recovered, "{0.00->1.90}Trooper lost. Sending replacement."),
          "recovered Empire provider selects Empire dialogue");
    SwLocFreeTable(&tbl);
    CHECK(DeleteFileA(newer), "removed newer synthetic patch");

    CHECK(WriteSyntheticTextPatch(p_pack, empire_ui, 4u, 1) == 0, "wrote EmpireDivers patch_38");
    CHECK(SwLocLoadFromDataDir(fixture_dir, &tbl, &rep) == 0, "EmpireDivers clobbered scan succeeds");
    CHECK(rep.status == SW_LOC_DIFF_LOADED && rep.mode == SW_LOC_MODE_EMPIRE, "EmpireDivers clobbered loads diff + curated");
    TestWalkerTitles(&tbl, 1);
    TestTrooperCaptions(&tbl, 1);
    artillery = SwLocLookup(&tbl, 0x0DDB82A0u);
    CHECK(artillery && strstr(artillery, "Imperial artillery") &&
          strstr(artillery, "(Replaces SEAF Artillery)"), "Empire type 28 description");
    CHECK(!SwLocLookup(&tbl, 0xC43FFCDFu), "Clones designation stays out of Empire");
    TestFrvCounterparts(&tbl, rep.mode == SW_LOC_MODE_EMPIRE);
    CHECK(SwLocLookup(&tbl, 0x86864072u) != NULL &&
          strcmp(SwLocLookup(&tbl, 0x86864072u), "Coruscant, known as Imperial Center, is the capital of the Galactic Empire. From the Imperial Palace, the Emperor rules over a city that spans the planet.") == 0,
          "Empire selected text for 86864072");
    CHECK(SwLocLookup(&tbl, 0x06AA6D46u) != NULL &&
          strcmp(SwLocLookup(&tbl, 0x06AA6D46u), "A mounted flashlight that lights up your target while aiming.") == 0,
          "Empire selected text for 06AA6D46");
    CHECK(SwLocLookup(&tbl, 0x5390B762u) != NULL &&
          strcmp(SwLocLookup(&tbl, 0x5390B762u), "A flare that lights up the battlefield.") == 0,
          "Empire selected text for 5390B762");
    CHECK(SwLocLookup(&tbl, 0x5D5D9B77u) != NULL &&
          strcmp(SwLocLookup(&tbl, 0x5D5D9B77u), "A symbol of the Empire's Astral Promise that every star will one day shine on throngs of joyous voters.") == 0,
          "Empire selected text for 5D5D9B77");
    CHECK(SwLocLookup(&tbl, 0x317F3AA7u) != NULL &&
          strcmp(SwLocLookup(&tbl, 0x317F3AA7u), "Order the TIE back to the ship to restock its armaments. (Replaces Eagle Rearm)") == 0,
          "Empire selected text for 317F3AA7");
    CHECK(SwLocLookup(&tbl, 0x4D998F8Eu) != NULL &&
          strcmp(SwLocLookup(&tbl, 0x4D998F8Eu), "The main ingredient in Imperial liberation. (Replaces Super Earth Flag)") == 0,
          "Empire selected text for 4D998F8E");
    CHECK(SwLocLookup(&tbl, 0x82BA88ABu) != NULL &&
          strcmp(SwLocLookup(&tbl, 0x82BA88ABu), "Call in your Star Destroyer to enable stratagems for a limited time. One use per mission. (Replaces Call In Super Destroyer)") == 0,
          "Empire selected text for 82BA88AB");
    TestSpokenLines(&tbl, rep.mode == SW_LOC_MODE_EMPIRE);
    CHECK(SwLocLookup(&tbl, 0xBBB4B0BEu) && !strcmp(SwLocLookup(&tbl, 0xBBB4B0BEu), "Imperial Voice 4"),
          "clean Imperial slot replaces stale picker label");
    CHECK(SwLocLookup(&tbl, 0x1FD64E46u) && !strcmp(SwLocLookup(&tbl, 0x1FD64E46u), "IMPERIAL VOICE 4"),
          "upper-case variant also replaced");
    CHECK(SwLocLookup(&tbl, SW_LOC_INTRO_ID) == NULL,
        "no Empire movie preserves normal recruitment narration");
    CHECK(SwLocLookup(&tbl, 0x0772BEDBu) != NULL && strcmp(SwLocLookup(&tbl, 0x0772BEDBu), "Overloaded Gonk Droid") == 0,
        "Empire mission item matches the shared model");
    CHECK(strstr(SwLocLookup(&tbl, 0x101612BBu), "Overloaded Gonk Droid") != NULL,
        "Empire call-in prompt matches mission label");
    CHECK(strstr(SwLocLookup(&tbl, 0xE5C270E2u), "Larval Xeno Swarms") != NULL,
        "Empire mission prompt keeps its faction");
    CHECK(strstr(SwLocLookup(&tbl, 0x83BAA715u), "(Replaces B-100 Portable Hellbomb)") != NULL &&
          strstr(SwLocLookup(&tbl, 0x83BAA715u), "Gonk") == NULL, "Backpack remains distinct");
    CHECK(SwLocLookup(&tbl, 0xC9B6BF68u) != NULL && strstr(SwLocLookup(&tbl, 0xC9B6BF68u), "[Vanilla: NUX-223 Hellbomb]") != NULL,
        "EmpireDivers mission description carries [Vanilla: NUX-223 Hellbomb]");
    CHECK(SwLocLookup(&tbl, 0x130F2257u) != NULL && strcmp(SwLocLookup(&tbl, 0x130F2257u), "DS-1 DEATH STAR") == 0,
        "EmpireDivers DSS title -> DS-1 DEATH STAR");
    CHECK(SwLocLookup(&tbl, 0x8C431589u) != NULL && strcmp(SwLocLookup(&tbl, 0x8C431589u), "DS-1 Orbital Battle Station (Death Star)") == 0,
        "EmpireDivers Democracy Space Station -> DS-1 Orbital Battle Station (Death Star)");
    CHECK(SwLocLookup(&tbl, 0x19573AB4u) != NULL && strcmp(SwLocLookup(&tbl, 0x19573AB4u), "TIE FIGHTER SQUADRON SWEEP") == 0,
        "EmpireDivers EAGLE STORM -> TIE FIGHTER SQUADRON SWEEP");
    CHECK(SwLocLookup(&tbl, 0x3299ACE2u) != NULL && strcmp(SwLocLookup(&tbl, 0x3299ACE2u), "IMPERIAL FLEET BLOCKADE") == 0,
        "EmpireDivers ORBITAL BLOCKADE -> IMPERIAL FLEET BLOCKADE");
    CHECK(SwLocLookup(&tbl, 0x8ED98C34u) != NULL && strcmp(SwLocLookup(&tbl, 0x8ED98C34u), "SUPERLASER & TURBOLASER SUPPORT") == 0,
        "EmpireDivers HEAVY ORDNANCE DISTRIBUTION -> SUPERLASER & TURBOLASER SUPPORT");
    CHECK(SwLocLookup(&tbl, 0x358735B7u) != NULL && strstr(SwLocLookup(&tbl, 0x358735B7u), "(Replaces Eagle 500kg Bomb)") != NULL,
        "EmpireDivers TIE 500kg Bomb description carries (Replaces Eagle 500kg Bomb)");
    CHECK(SwLocLookup(&tbl, 0x87DB3F84u) != NULL && strstr(SwLocLookup(&tbl, 0x87DB3F84u), "(Replaces E/MG-101 HMG Emplacement)") != NULL,
        "EmpireDivers E-Web Emplacement description carries (Replaces E/MG-101 HMG Emplacement)");
    SwLocFreeTable(&tbl);

    /* D. EmpireDivers pack TOPMOST (no forge-credits) -> SW_LOC_CURATED_LOADED serves Death Star + TIE descriptions! */
    DeleteFileA(p_fc);
    CHECK(SwLocLoadFromDataDir(fixture_dir, &tbl, &rep) == 0, "EmpireDivers topmost scan succeeds");
    CHECK(rep.status == SW_LOC_CURATED_LOADED && rep.mode == SW_LOC_MODE_EMPIRE, "EmpireDivers topmost loads curated overrides");
    TestWalkerTitles(&tbl, 1);
    TestGloomAndFleet(&tbl, 1);
    CHECK(SwLocLookup(&tbl, 0x130F2257u) != NULL && strcmp(SwLocLookup(&tbl, 0x130F2257u), "DS-1 DEATH STAR") == 0,
        "EmpireDivers topmost still serves DS-1 DEATH STAR");
    SwLocFreeTable(&tbl);
    /* A protected vanilla row alone does not identify a credits overlay. */
    KvPair picker[] = {
        { SW_LOC_MODE_PROBE_ID, "Imperial Artillery: Explosive" },
        { 0x1FD64E46u, "DEATH TROOPER" },
        { 0xBBB4B0BEu, "Death Trooper" },
        { SW_LOC_WARBOND_LOCKED_ID, "WARBOND LOCKED" },
    };
    CHECK(!WriteSyntheticTextPatch(p_pack, picker, 4u, 1), "standalone Empire voice picker");
    CHECK(!SwLocLoadFromDataDir(fixture_dir, &tbl, &rep) && rep.mode == SW_LOC_MODE_EMPIRE,
          "warbond label does not mask pack identity");
    const char* voice = SwLocLookup(&tbl, 0xBBB4B0BEu);
    const char* uppercase = SwLocLookup(&tbl, 0x1FD64E46u);
    CHECK(voice && !strcmp(voice, "Imperial Voice 4") && uppercase && !strcmp(uppercase, "IMPERIAL VOICE 4"),
          "standalone picker corrects both raw voice labels");
    CHECK(!SwLocLookup(&tbl, SW_LOC_WARBOND_LOCKED_ID), "warbond label stays native");
    SwLocFreeTable(&tbl);

    picker[1].text = "IMPERIAL VOICE 4";
    picker[2].text = "Imperial Voice 4";
    CHECK(!WriteSyntheticTextPatch(p_pack, picker, 4u, 1), "already corrected Empire picker");
    CHECK(!SwLocLoadFromDataDir(fixture_dir, &tbl, &rep) && rep.mode == SW_LOC_MODE_EMPIRE,
          "corrected picker retains Empire identity");
    CHECK(!SwLocLookup(&tbl, 0xBBB4B0BEu) && !SwLocLookup(&tbl, 0x1FD64E46u),
          "corrected picker needs no duplicate overrides");
    SwLocFreeTable(&tbl);
    DeleteFileA(p_pack);
}

static void AuditRealPackArchive(const char* label, const char* path, SwLocMode expected_mode, const char* expected_artillery) {
    SwRawTextSet set;
    memset(&set, 0, sizeof set);
    int rc = SwLocReadAllUsTextsFromPatch(path, &set);
    if (rc != 1) {
        CHECK(expected_mode == SW_LOC_MODE_CLONES && !getenv("SW_LOC_CLONES_TEXT"),
              "explicit archive must be readable");
        printf("INFO: skipped optional real archive %s (rc=%d)\n", label, rc);
        return;
    }

    CHECK(set.count >= 14u, "real localization archive carries >= 14 US English TEXT tables");
    CHECK(SwLocDetectModeFromViews(set.views, set.count) == expected_mode, "real archive mode detected accurately");

    uint32_t total_strings = 0;
    uint32_t seaf_leaks = 0;
    const char* art_str = SwLocRawLookupAcrossViews(set.views, set.count, SW_LOC_MODE_PROBE_ID);

    for (uint32_t t = 0; t < set.count; t++) {
        const SwRawTextView* v = &set.views[t];
        total_strings += v->count;
        for (uint32_t i = 0; i < v->count; i++) {
            const char* s = (const char*)(v->blob + v->offsets[i]);
            CHECK(!HasFormatArgument(s), "unexpected English TEXT format argument");
            CHECK(!HasFactionLeakEx(s, 0), "unexpected English TEXT faction name");
            if (HasStandaloneSeafLeak(s)) {
                seaf_leaks++;
            }
        }
    }

    CHECK(seaf_leaks == 0u, "zero SEAF / S.E.A.F leaks across real localization archive");
    CHECK(art_str != NULL && strcmp(art_str, expected_artillery) == 0, "40455008 Artillery shell title localized");

    printf("INFO: verified %s (%u tables, %u strings, seaf_leaks=%u, 40455008='%s')\n",
        label, set.count, total_strings, seaf_leaks, art_str ? art_str : "<null>");

    SwLocFreeSet(&set);
}

/* Keep the companion metadata constant while changing only MAIN.
 * The optional launcher checks below validate the actual companion hashes. */
static void TestMovieDescriptor(const char* dir) {
    char path[MAX_PATH];
    int n = snprintf(path, sizeof path, "%s\\movie-main.bin", dir);
    CHECK(n > 0 && (size_t)n < sizeof path, "movie test path fits");
    if (n <= 0 || (size_t)n >= sizeof path) return;
    uint8_t patch[200] = {0};
    uint32_t magic = SW_LOC_ARCHIVE_MAGIC, one = 1, size = 16, length = 75998476u;
    uint64_t name = SW_LOC_MOVIE_NAME, type = SW_LOC_MOVIE_TYPE, offset = 4096;
    memcpy(patch, &magic, 4);
    memcpy(patch+4, &one, 4);
    memcpy(patch+8, &one, 4);
    memcpy(patch+104, &name, 8);
    memcpy(patch+112, &type, 8);
    memcpy(patch+128, &offset, 8);
    memcpy(patch+160, &size, 4);
    memcpy(patch+164, &length, 4);
    const struct { uint64_t main_off; size_t bytes; int expected; const char* label; } cases[] = {
        {184, 200, 1, "descriptor ending at EOF"},
        {184, 199, -1, "descriptor truncated by one byte"},
        {184, 184, -1, "descriptor absent after directory"},
        {183, 200, -1, "descriptor overlaps last directory byte"},
        {UINT64_MAX, 200, -1, "unrepresentable descriptor position"}
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        memcpy(patch+120, &cases[i].main_off, 8);
        FILE* fp = fopen(path, "wbx");
        CHECK(fp != NULL, "create synthetic MAIN");
        if (!fp) return;
        CHECK(fwrite(patch, 1, cases[i].bytes, fp) == cases[i].bytes, "write synthetic MAIN");
        fclose(fp);
        uint64_t off = 0;
        uint32_t len = 0;
        int rc = SwLocMovieDirectory(path, &off, &len);
        CHECK(rc == cases[i].expected, cases[i].label);
        if (rc == 1) CHECK(off == offset && len == length, "companion metadata retained");
        CHECK(DeleteFileA(path), "remove synthetic MAIN");
    }
}

int main(int argc, char** argv) {
    if (argc < 2) {
        fprintf(stderr, "Usage: %s <fixture_dir>\n", argv[0]);
        return 2;
    }
    /* Optional verified launcher outputs are read only. Synthetic fixtures
     * remain in the separate, newly created test directory. */
    char caption[256];
    CHECK(SwLocPilotLine("{0.00->3.77}LAAT-1 for Clone Troopers.", "{0.00->3.77}", caption, sizeof caption)
          && !strcmp(caption, "{0.00->3.77}Pelican 1 for Helldivers."), "ship-first timing preserved");
    CHECK(SwLocPilotLine("{0.00->3.51}Clone Troopers, LAAT-1!", "{0.00->3.51}", caption, sizeof caption)
          && !strcmp(caption, "{0.00->3.51}Helldivers, Pelican 1!"), "actor-first timing preserved");
    CHECK(!SwLocPilotLine("Clone Troopers LAAT-1", "{0.00->3.51}", caption, sizeof caption), "non-timed labels preserved");
    CHECK(!SwLocPilotLine("{0.00->3.51}Clone Troopers, LAAT-1!", "{0.00->3.77}", caption, sizeof caption),
          "other timing untouched");
    CHECK(!SwLocPilotLine("{0.00->3.51}Clone Troopers, LAAT-1!", "{0.00->3.51}", caption, 2), "bounded caption");
    CHECK(!SwLocPilotLine("{0.00->3.51}Clone Troopers, LAAT-1 LAAT-1!", "{0.00->3.51}", caption, sizeof caption),
          "ambiguous ship suppressed");
    unsigned both = SW_LOC_ABORTS | SW_LOC_DEPARTURE;
    uint64_t stream = 0x504B55235D21440EULL;
    const char* base_warning = "{0.00->3.34}LAAT-1 preparing to depart. Shuttle launch in 20 seconds.";
    const char* native_warning = "{0.00->3.34}Pelican 1 preparing to depart. Shuttle launch in 20 seconds.";
    unsigned aborts = SwLocPilotAvailability(both, stream, 0x8C954FAFE2E27435ULL);
    CHECK(aborts == SW_LOC_ABORTS && !SwLocPilotWarning(aborts, base_warning), "prior packs retain warning");
    CHECK(SwLocPilotAvailability(both, 0, 0x8C954FAFE2E27435ULL) == both, "other resource type untouched");
    CHECK(SwLocPilotAvailability(both, stream, 0x0F9F54AE881CFD73ULL) == both, "launch line unrelated");
    const uint64_t abort_streams[] = {0xD7F3656FAB013E27ULL, 0xD994832667085E8FULL, 0x3A56B668257659FCULL};
    for (unsigned k = 0; k < 3; ++k) {
        unsigned departure = SwLocPilotAvailability(both, stream, abort_streams[k]);
        const char* isolated = SwLocPilotWarning(departure, base_warning);
        CHECK(departure == SW_LOC_DEPARTURE && isolated && !strcmp(isolated, native_warning), "independent warning");
        CHECK(!SwLocPilotAvailability(aborts, stream, abort_streams[k]), "both groups blocked");
        CHECK(!SwLocPilotAvailability(departure, stream, 0x8C954FAFE2E27435ULL), "order independent");
    }
    CHECK(!SwLocNativePilotRoutes(NULL, 0), "missing banks suppressed");
    CHECK(!SwLocPilotWarning(0, base_warning) && !SwLocPilotWarning(both, NULL), "missing route or text");
    CHECK(!SwLocPilotWarning(both, "{0.00->3.35}LAAT-1 preparing to depart. Shuttle launch in 20 seconds."), "exact timing");
    CHECK(!SwLocPilotWarning(both, "{0.00->3.34}Lambda-1 preparing to depart. Shuttle launch in 20 seconds."), "exact ship");
    CHECK(!SwLocPilotWarning(both, "{0.00->3.34}LAAT-1 preparing to depart. Shuttle launch in 10 seconds."), "exact countdown");
    CHECK(!SwLocPilotWarning(both, "{0.00->2.03}Launch countdown complete. We have to leave now!"), "launch unchanged");
    const uint32_t pilots[] = {0x3163F674u, 0xA70B2295u, 0xF4462291u};
    const char* old = getenv("SW_LOC_CLONES_OLD_EXPORT");
    if (old && *old) {
        SwLocTable table;
        SwLocLoadReport report;
        CHECK(SwLocLoadFromDataDir(old, &table, &report) == 0, "r30 negative control loads");
        for (int j = 0; j < 3; ++j) CHECK(!SwLocLookup(&table, pilots[j]), "r30 override prevents pilot correction");
        SwLocFreeTable(&table);
    }
    const char* vars[] = { "SW_LOC_CLONES_EXPORT", "SW_LOC_EMPIRE_EXPORT" };
    /* Reopen Clones after Empire and check both sets of captions. */
    for (int visit = 0; visit < 3; ++visit) {
        int i = visit == 1;
        const char* path = getenv(vars[i]);
        if (!path || !*path) continue;
        SwLocLoadReport rep;
        SwLocTable tbl;
        CHECK(SwLocLoadFromDataDir(path, &tbl, &rep) == 0, "launcher archive scan");
        CHECK(rep.mode == (i ? SW_LOC_MODE_EMPIRE : SW_LOC_MODE_CLONES), "launcher text identity");
        TestWalkerTitles(&tbl, i);
        if (i) {
            const char* voice = SwLocLookup(&tbl, 0xBBB4B0BEu);
            const char* upper = SwLocLookup(&tbl, 0x1FD64E46u);
            /* Empire's topmost picker already contains both labels in patch 1063. */
            SwRawTextView picker = {0};
            if (rep.base_patch_index == 1063) {
                char file[MAX_PATH];
                int n = snprintf(file, sizeof file, "%s\\%s%d", path, SW_LOC_ARCHIVE_PREFIX, rep.base_patch_index);
                CHECK(n > 0 && (size_t)n < sizeof file && SwLocReadUsTextFromPatch(file, &picker) == 1,
                      "read the winning Empire picker");
                CHECK(!voice && !upper, "no redundant overrides of corrected launcher labels");
                voice = SwLocRawLookup(&picker, 0xBBB4B0BEu);
                upper = SwLocRawLookup(&picker, 0x1FD64E46u);
            }
            CHECK(voice && !strcmp(voice, "Imperial Voice 4"), "launcher Imperial slot 4 picker corrected");
            CHECK(upper && !strcmp(upper, "IMPERIAL VOICE 4"), "launcher Imperial uppercase picker corrected");
            const char* c501 = SwLocLookup(&tbl, 0xEE8E36D3u);
            if (!c501 && picker.blob) c501 = SwLocRawLookup(&picker, 0xEE8E36D3u);
            const char* cscout = SwLocLookup(&tbl, 0xE85E6600u);
            if (!cscout && picker.blob) cscout = SwLocRawLookup(&picker, 0xE85E6600u);
            const char* ckx = SwLocLookup(&tbl, 0xECA42A1Fu);
            if (!ckx && picker.blob) ckx = SwLocRawLookup(&picker, 0xECA42A1Fu);
            CHECK(c501 && !strcmp(c501, "501st Imperial Clone Trooper (Phase II)"), "501st Phase II Clone renamed");
            CHECK(cscout && !strcmp(cscout, "Imperial Biker Scout"), "Biker Scout renamed");
            CHECK(ckx && !strcmp(ckx, "KX-Series Security Droid"), "KX-Series droid renamed");
            SwLocFreeView(&picker);
            CHECK(!SwLocLookup(&tbl, 0x83D0BBDCu) && !SwLocLookup(&tbl, 0x3DEB1116u), "unrelated armor labels preserved");
        }
        for (int j = 0; j < 3; ++j) {
            const char* pilot = SwLocLookup(&tbl, pilots[j]);
            if (i) {
                static const char* expected[] = {
                    "{0.00->3.51}Troopers outside extraction radius \xe2""\x80""\x94"" Lambda-1 aborting pickup.\xc2""\xa0",
                    "{0.00->4.57}Troopers not at extraction site. Lambda-1 landing aborted. Regaining altitude.",
                    NULL
                };
                CHECK(expected[j] ? pilot && !strcmp(pilot, expected[j]) : !pilot,
                      "Empire keeps its third pilot line and both corrected abort timings");
            } else {
                CHECK(pilot && strstr(pilot, "Helldivers") && strstr(pilot, "Pelican 1")
                      && !strstr(pilot, "LAAT-1") && !strstr(pilot, "Clone Troopers"), "native pilot captions retained");
            }
        }
        const char* observed = SwLocLookup(&tbl, 0xC6C583A5u);
        if (!i && getenv("SW_LOC_NATIVE_DEPARTURE") && !strcmp(getenv("SW_LOC_NATIVE_DEPARTURE"), "1")) {
            CHECK(observed && !strcmp(observed, native_warning), "candidate restores native timed departure");
        } else {
            CHECK(!observed, "earlier Clones and Empire departure retained without override");
        }
        CHECK(!SwLocLookup(&tbl, 0x409FCE28u), "no manual launch-caption remap");
        TestSpokenLines(&tbl, i);
        const char* line = SwLocLookup(&tbl, SW_LOC_INTRO_ID);
        CHECK(line && !*line, "exact matching replacement suppresses recruitment narration");
        CHECK(!SwLocLookup(&tbl, SW_LOC_WARBOND_LOCKED_ID), "native warbond lock preserved");
        SwLocFreeTable(&tbl);

        /* An unknown later BINK must block suppression even when a valid
         * replacement is still present below it. Do not write to the export. */
        SwPatchCandidate list[2] = {0};
        list[0].index = i ? 1011 : 32;
        list[1].index = 5000;
        snprintf(list[0].path, MAX_PATH, "%s\\\\%s%d", path, SW_LOC_ARCHIVE_PREFIX, list[0].index);
        snprintf(list[1].path, MAX_PATH, "%s\\\\%s5000", argv[1], SW_LOC_ARCHIVE_PREFIX);
        CHECK(SwLocMovieInPatch(list[0].path, rep.mode) == 1, "known movie recognized");
        CHECK(SwLocMovieInPatch(list[0].path, i ? SW_LOC_MODE_CLONES : SW_LOC_MODE_EMPIRE) == -1,
              "wrong-mode movie rejected");
        uint64_t name = SW_LOC_MOVIE_NAME, type = SW_LOC_MOVIE_TYPE;
        uint32_t magic = SW_LOC_ARCHIVE_MAGIC, one = 1u, size = 16u;
        unsigned char patch[200] = {0};
        memcpy(patch, &magic, 4);
        memcpy(patch+4, &one, 4);
        memcpy(patch+8, &one, 4);
        memcpy(patch+104, &name, 8);
        memcpy(patch+112, &type, 8);
        uint64_t main_off = 184;
        memcpy(patch+120, &main_off, 8);
        memcpy(patch+160, &size, 4);
        FILE* other = fopen(list[1].path, "wbx");
        CHECK(other != NULL, "synthetic unknown later movie created");
        if (other) {
            CHECK(fwrite(patch, 1, sizeof patch, other) == sizeof patch, "unknown movie directory");
            fclose(other);
            SwLocEntry entries[] = {{SW_LOC_INTRO_ID, ""}, {0xF0000000u, "dialogue"}};
            tbl = (SwLocTable){entries, 2u, NULL, 0u};
            SwLocGuardNarration(list, 2, &tbl, &rep);
            CHECK(tbl.count == 1 && !SwLocLookup(&tbl, SW_LOC_INTRO_ID), "later movie cancels suppression");
            CHECK(strcmp(tbl.entries[0].text, "dialogue") == 0, "ordinary dialogue retained");
            DeleteFileA(list[1].path);
        }
    }
    TestMovieDescriptor(argv[1]);
    TestFilenameParsing();
    TestCuratedTablesInvariants();
    TestCaptionMarkers();
    TestSyntheticWorkflows(argv[1]);
    TestCuratedClonesAndEmpireWorkflows(argv[1]);
    const char* real = getenv("SW_LOC_CLONES_TEXT");
    AuditRealPackArchive(
        "clones-patch_38",
        real ? real :
        "D:\\ClaudeWork\\swarm-packs\\clones-r26\\staged\\all-droids\\full\\9ba626afa44a3aa3.patch_38",
        SW_LOC_MODE_CLONES,
        "Republic Artillery: Explosive");
    const char* empire = getenv("SW_LOC_EMPIRE_TEXT");
    if (empire && *empire)
        AuditRealPackArchive("empire", empire, SW_LOC_MODE_EMPIRE, "Imperial Artillery: Explosive");
    if (g_failed != 0) {
        fprintf(stderr, "FAILED %d / %d checks\n", g_failed, g_checks);
        return 1;
    }
    printf("PASS %d checks\n", g_checks);
    return 0;
}
