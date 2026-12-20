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
    if (!s) return 0;
    size_t n = strlen(s);
    if (!n) return 0;
    const char* tag = s[n-1] == ')' ? strstr(s, " (Replaces ") : s[n-1] == ']' ? strstr(s, " [Vanilla: ") : NULL;
    return tag && strchr(tag, s[n-1]) == s+n-1 ? (size_t)(tag-s) : n;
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

/* Only an actual trailing counterpart tag is exempt. Words in body text
 * and following a malformed tag are still checked. */
static int ContainsTerm(const char* s, const char* const* terms, size_t count, int plural) {
    size_t end = BodyLengthWithoutVanillaTag(s);
    for (size_t i = 0; i < end; ++i) {
        if (!isalpha((unsigned char)s[i]) || (i && isalnum((unsigned char)s[i-1]))) continue;
        for (size_t j = 0; j < count; ++j) {
            if (tolower((unsigned char)s[i]) != terms[j][0]) continue;
            size_t n = strlen(terms[j]);
            if (i+n > end || _strnicmp(s+i, terms[j], n)) continue;
            if (plural && i+n < end && tolower((unsigned char)s[i+n]) == 's') ++n;
            if (i+n == end || !isalnum((unsigned char)s[i+n])) return 1;
        }
    }
    return 0;
}

static int IsPrecededByCompassPoint(const char* s, size_t prep_pos) {
    static const char* const points[] = {
        "n", "s", "e", "w", "ne", "nw", "se", "sw",
        "north", "south", "east", "west",
        "northeast", "northwest", "southeast", "southwest"
    };
    if (prep_pos == 0 || !isspace((unsigned char)s[prep_pos - 1])) return 0;
    size_t end_pt = prep_pos;
    while (end_pt > 0 && isspace((unsigned char)s[end_pt - 1])) --end_pt;
    size_t start_pt = end_pt;
    while (start_pt > 0 && isalpha((unsigned char)s[start_pt - 1])) --start_pt;
    if (start_pt == end_pt || (start_pt > 0 && isalnum((unsigned char)s[start_pt - 1]))) return 0;
    size_t len = end_pt - start_pt;
    for (size_t k = 0; k < sizeof points / sizeof *points; ++k) {
        if (strlen(points[k]) == len && !_strnicmp(s + start_pt, points[k], len)) return 1;
    }
    return 0;
}

static int ContainsSeAbbrev(const char* s) {
    static const char* const preps[] = {"to", "of"};
    size_t end = BodyLengthWithoutVanillaTag(s);
    for (size_t i = 0; i < end; ++i) {
        if (!isalpha((unsigned char)s[i]) || (i && isalnum((unsigned char)s[i-1]))) continue;
        for (size_t j = 0; j < sizeof preps / sizeof *preps; ++j) {
            if (i + 2 >= end || _strnicmp(s + i, preps[j], 2) || !isspace((unsigned char)s[i + 2])) continue;
            size_t ws = i + 2;
            while (ws < end && isspace((unsigned char)s[ws])) ++ws;
            if (ws + 2 > end || _strnicmp(s + ws, "se", 2)) continue;
            if (ws + 2 < end && (isalnum((unsigned char)s[ws + 2]) ||
                                 (s[ws + 2] == '-' && ws + 3 < end && isalnum((unsigned char)s[ws + 3])))) continue;
            if (j == 0 && IsPrecededByCompassPoint(s, i)) continue;
            return 1;
        }
    }
    return 0;
}

/* Keep the original pack checks separate. The raw Peacemaker text uses
 * SEAFS, which is also disallowed after the overrides have been applied. */
static int HasPackLeak(const char* s) {
    static const char* const factions[] = {"helldiver", "super earth", "automaton", "terminid", "illuminate"};
    static const char* const army[] = {"seaf", "s.e.a.f"};
    return ContainsTerm(s, factions, sizeof factions / sizeof *factions, 1) ||
           ContainsTerm(s, army, sizeof army / sizeof *army, 0);
}

static int HasFactionLeak(const char* s) {
    static const char* const terms[] = {
        "hell-diver", "hell diver", "helldrop", "hell-drop", "hell drop",
        "super-earth", "superearth", "super of earth",
        "seaf", "s.e.a.f", "s-e-a-f", "s e a f",
        "ministry", "ministries", "dss", "d.s.s", "democracy", "democratic", "democratization",
        "democratize", "undemocratic", "liberty", "freedom", "coretta", "kelly", "federation",
        "hellpod", "hell pod", "hellbomb", "hell bomb", "pelican", "eagle",
        "truth enforcer", "martian armory", "new mombasa", "exosuit", "hellbot",
        "frv", "lav", "bastion tank", "seismic probe", "tactical video camera", "sos beacon",
        "liberator", "truth whisperer", "a the galactic"
    };
    return HasPackLeak(s) ||
           ContainsTerm(s, terms, sizeof terms / sizeof *terms, 1) ||
           ContainsSeAbbrev(s);
}

/* Keep compounds like AT-ST and ARC-170 intact. The game expands #DAYS
 * and #SECONDS to numbers. Only the named systems and two vocal effects
 * intentionally repeat a visible word. */
static int HasDoubledWord(uint32_t id, const char* s) {
    const char* previous = NULL;
    size_t length = 0;
    for (const char* p = s; *p;) {
        /* Emphasis and color tags do not separate words on screen. */
        if (*p == '<' && (!strncmp(p, "<i=", 3) || !strncmp(p, "</i>", 4) ||
                          !strncmp(p, "<c=", 3) || !strncmp(p, "</c>", 4))) {
            const char* end = strchr(p, '>');
            if (end) { p = end + 1; continue; }
        }
        if ((unsigned char)p[0] == 0xC2 && (unsigned char)p[1] == 0xA0) {
            p += 2; /* nonbreaking space */
            continue;
        }
        if (!isalnum((unsigned char)*p)) {
            if (!isspace((unsigned char)*p)) previous = NULL;
            ++p;
            continue;
        }
        const char* start = p++;
        while (isalnum((unsigned char)*p) ||
               ((*p == '-' || *p == '/') && isalnum((unsigned char)p[1]))) ++p;
        size_t n = (size_t)(p-start);
        if (previous && length == n && !_strnicmp(previous, start, n)) {
            int unit = previous > s && previous[-1] == '#' &&
                ((n == 4 && !_strnicmp(start, "days", n)) || (n == 7 && !_strnicmp(start, "seconds", n)));
            int intentional = ((id == 0x22451707u || id == 0x7BBBECA9u) && n == 4 && !_strnicmp(start, "lynx", n)) ||
                (id == 0xFACD3995u && n == 5 && !_strnicmp(start, "kurri", n)) ||
                (id == 0x75BB4B3Bu && n == 3 && !_strnicmp(start, "pew", n)) ||
                (id == 0x2DCF4B94u && n == 3 && !_strnicmp(start, "hey", n));
            if (!unit && !intentional) return 1;
        }
        previous = start;
        length = n;
    }
    return 0;
}

static const char* NextPlaceholder(const char* p, size_t* length) {
    while ((p = strchr(p, '#')) != NULL) {
        ++p;
        if (!isupper((unsigned char)*p)) continue;
        *length = strspn(p, "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_");
        return p;
    }
    return NULL;
}

static int TokenOccurrences(const char* s, const char* token, size_t length) {
    int count = 0;
    size_t n;
    while ((s = NextPlaceholder(s, &n)) != NULL) {
        if (n == length && !memcmp(s, token, n)) ++count;
        s += n;
    }
    return count;
}

static int SamePlaceholders(const char* a, const char* b) {
    if (!strcmp(a, b)) return 1;
    const char* token = a;
    size_t n;
    int balance = 0;
    while ((token = NextPlaceholder(token, &n)) != NULL) {
        if (TokenOccurrences(a, token, n) != TokenOccurrences(b, token, n)) return 0;
        ++balance;
        token += n;
    }
    while ((b = NextPlaceholder(b, &n)) != NULL) {
        --balance;
        b += n;
    }
    return balance == 0;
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
    /* Permit = model + upper, #PREFIX #NAME (0x3614D9C0) = model + cased, tray = upper, world prompt = cased. */
    const struct {
        uint32_t model, upper, cased, description;
        const char *tray, *prompt, *source;
    } rows[] = {
        {0x251F0488u, 0xBEC9DDD0u, 0x2BCEAC30u, 0x4A31736Du, "SCOUT WALKER",
         "Scout Walker", "[Vanilla: EXO-45 Patriot Exosuit]"},
        {0xA5BA4702u, 0x5C08ACECu, 0x0AF4407Cu, 0xB7EA95AFu, empire ? "ASSAULT WALKER" : "HEAVY WALKER",
         empire ? "Assault Walker" : "Heavy Walker", "[Vanilla: EXO-49 Emancipator Exosuit]"},
        {0x297D3AE2u, 0x318A2CE1u, 0xDA54CCA2u, 0x6D9D6876u, "FLAME WALKER",
         "Flame Walker", "[Vanilla: EXO-51 Lumberer Exosuit]"},
        {0x60AE1179u, 0x52A77F81u, 0x896FC827u, 0x3A956C28u, "BREACHER WALKER",
         "Breacher Walker", "[Vanilla: EXO-55 Breakthrough Exosuit]"}
    };
    char permits[4][64], prefixed[4][64];
    const char* model = empire ? "AT-ST" : "AT-TE";
    for (size_t i = 0; i < sizeof rows / sizeof *rows; ++i) {
        const char* code = SwLocLookup(tbl, rows[i].model);
        const char* upper = SwLocLookup(tbl, rows[i].upper);
        const char* cased = SwLocLookup(tbl, rows[i].cased);
        const char* description = SwLocLookup(tbl, rows[i].description);
        CHECK(code && !strcmp(code, model), "walker model");
        CHECK(upper && !strcmp(upper, rows[i].tray), "walker HUD");
        CHECK(cased && !strcmp(cased, rows[i].prompt), "walker prompt");
        CHECK(cased && !SwLocContainsCI(cased, model), "walker cased title omits model prefix");
        const char* cite = description ? strstr(description, rows[i].source) : NULL;
        CHECK(cite && !strcmp(cite, rows[i].source) && strstr(description, model), "walker counterpart suffix");
        int n = snprintf(permits[i], sizeof permits[i], "%s %s", code ? code : "", upper ? upper : "");
        CHECK(n > 0 && (size_t)n < sizeof permits[i] && !HasDoubledWord(0, permits[i]) &&
              !strstr(permits[i], "AT-ST AT-ST") && !strstr(permits[i], "AT-TE AT-TE"),
              "ship permit has one model code");
        int m = snprintf(prefixed[i], sizeof prefixed[i], "%s %s", code ? code : "", cased ? cased : "");
        CHECK(m > 0 && (size_t)m < sizeof prefixed[i] && !HasDoubledWord(0, prefixed[i]) &&
              !strstr(prefixed[i], "AT-ST AT-ST") && !strstr(prefixed[i], "AT-TE AT-TE"),
              "#PREFIX #NAME walker composition has one model code");
        for (size_t j = 0; j < i; ++j) {
            CHECK(strcmp(permits[i], permits[j]), "four distinct walker permits");
            CHECK(strcmp(prefixed[i], prefixed[j]), "four distinct #PREFIX #NAME walker titles");
        }
    }
}

static void TestArmoryAndSpeakers(const SwLocTable* tbl, int empire) {
    const KvPair expected[] = {
        {0x130F2257u, empire ? "DS-1 DEATH STAR" : "REPUBLIC STARBASE"},
        {0x09ECBFCAu, empire ? "ISB Operative" : "Republic Operative"},
        {0x5494BBA9u, empire ? "ISB OPERATIVE" : "REPUBLIC OPERATIVE"},
        {0x03931BE6u, "Requisition the <c=FFFFE900>THERMAL GRENADE LAUNCHER</c> stratagem."},
        {0x70FCAAEEu, "SECURE SHOULDER HOLOCAM"},
        {0x8C4F940Bu, "SEISMIC SENSOR DROID"},
        {0x1D8E45A5u, "{0.00->1.25}Carrier on the way!"},
        {0xD4383E1Du, empire ? "The <i=1>Medium Repeating Blaster stratagem</i> is available on all missions." :
                                "The <i=1>Squad Repeater stratagem</i> is available on all missions."},
        {0x6B714509u, empire ? "TIE Pilot" : "LAAT Pilot"},
        {0x90C53166u, empire ?
            "{0.34->5.90}The fires of their foundries are nothing compared to the might of the Galactic Empire." :
            "{0.34->5.90}The fires of their foundries are nothing compared to the resolve of the Republic."},
        {0xDFF8AB7Cu, empire ?
            "Houses the TIE Fighter & Lambda Shuttle. Also receives deliveries of materiel, supplies, personnel, and fuel." :
            "Houses the ARC-170 Fighter & LAAT Gunship. Also receives deliveries of materiel, supplies, personnel, and fuel."},
        {0x90F2EA83u, empire ? "BTX-45" : "DC-45P"},
        {0xCA29B99Bu, "HEAVY PLASMA CANNON"}, {0x7DB0DDCFu, "Heavy Plasma Cannon"},
        {0x9C8CAC2Du, empire ? "SE-34" : "DC-34"},
        {0xEC24375Au, empire ? "ARMOR-PIERCING PISTOL" : "SABOT DART PISTOL"},
        {0xFF6467A5u, empire ? "Armor-Piercing Pistol" : "Sabot Dart Pistol"},
        {0xF021317Fu, empire ? "DLT-20A" : "DC-15X"},
        {0x90FC3C24u, empire ? "LONG-BLASTER RIFLE" : "RECON SNIPER RIFLE"},
        {0xF921B24Au, empire ? "Long-Blaster Rifle" : "Recon Sniper Rifle"},
        {0x3F0BD05Au, empire ? "TIE 500KG BOMB" : "ARC-170 500KG BOMB"},
        {0xB279D59Fu, empire ? "TIE 500kg Bomb" : "ARC-170 500kg Bomb"},
        {0xEF80F227u, "TURBOLASER PRECISION STRIKE"},
        {0x537B7C23u, empire ?
            "There exists nothing in this galaxy more powerful than a well-armed citizen of the Galactic Empire." :
            "There exists nothing in this galaxy more powerful than a well-armed citizen of the Galactic Republic."},
        {0x1354AB90u, empire ?
            "Upload the gathered footage to Imperial Command" :
            "Upload the gathered footage to Republic Command"},
        {0x81EF2B8Au, empire ?
            "\nUpload the gathered footage to Imperial Command\n" :
            "\nUpload the gathered footage to Republic Command\n"},
        {0x3C77A54Eu, empire ?
            "Record footage of the victories of the Empire!" :
            "Record footage of the victories of the Republic!"},
        {0x56FBD4B3u, empire ?
            "Record footage of the victories of the Empire!" :
            "Record footage of the victories of the Republic!"}
    };
    const char* tendra = SwLocLookup(tbl, 0x2437AC05u);
    const char* lava_news = SwLocLookup(tbl, 0x5C5F7C6Bu);
    CHECK(tendra && strstr(tendra, "an arsenic-based lifeform") && !strstr(tendra, "a arsenic-based"),
          "0x2437AC05 article agreement");
    CHECK(lava_news && strstr(lava_news, "planets have been recovered") && !strstr(lava_news, "planets has been"),
          "0x5C5F7C6B plural verb agreement");
    const KvPair imperial[] = {
        {0x16406C29u, "IMPERIAL BIKER SCOUT"}, {0x56D77FACu, "Imperial Biker Scout"},
        {0xAAC8A758u, "Biker Scout reconnaissance armor and amber-visored flight helmet for Imperial patrol teams. (Replaces A-9 Helljumper)"},
        {0xD88D07C0u, "IMPERIAL BIKER SCOUT"}, {0xE85E6600u, "Imperial Biker Scout"},
        {0x46A2AC16u, "KX-SERIES SECURITY DROID"}, {0x996FDD44u, "KX-Series Security Droid"},
        {0x6E80EDD5u, "IMPERIAL SHADOW GUARD"}, {0xECA42A1Fu, "Imperial Shadow Guard"},
        {0x1EFFB74Cu, "Wet Weather Trooper - Sapper"}
    };
    const KvPair republic[] = {
        {0xA5606C67u, "Brought to you by Republic Intelligence. Undivided attention is mandatory."},
        {0xDDECE6B1u, "The Republic Intelligence Directorate"},
        {0xC43FFCDFu, "DC-15LE"}, {0x64A0A14Du, "HEAVY REPEATER"}, {0x7A3258E4u, "Heavy Repeater"}
    };
    const KvPair citations[] = {
        {0xC385B29Cu, "(Replaces PLAS-45 Epoch)"}, /* Build 25480438, observed stratagem 45. */
        {0xEB0D2A54u, "(Replaces P-34 Breacher)"},
        {0xADDF6149u, "(Replaces R/40-K Hot-shot Marksman Rifle)"},
        {0x358735B7u, "(Replaces Eagle 500kg Bomb)"},
        {0x5E5C841Du, "(Replaces RE-824 Bearer of the Standard)"}
    };
    const KvPair* local = empire ? imperial : republic;
    size_t count = empire ? sizeof imperial / sizeof *imperial : sizeof republic / sizeof *republic;
    for (size_t i = 0; i < sizeof expected / sizeof *expected; ++i) {
        const char* value = SwLocLookup(tbl, expected[i].id);
        CHECK(value && !strcmp(value, expected[i].text), expected[i].text);
    }
    for (size_t i = 0; i < count; ++i) {
        const char* value = SwLocLookup(tbl, local[i].id);
        CHECK(value && !strcmp(value, local[i].text), local[i].text);
    }
    for (size_t i = 0; i < sizeof citations / sizeof *citations; ++i) {
        const char* value = SwLocLookup(tbl, citations[i].id);
        CHECK(value && strstr(value, citations[i].text), citations[i].text);
    }
    if (!empire) {
        const char* rates = SwLocLookup(tbl, 0x5E7B2F83u);
        const char* recoil = SwLocLookup(tbl, 0xBD3EC2F6u);
        CHECK(rates && recoil && strstr(rates, "DC-15LE Heavy Repeater") && strstr(recoil, "DC-15LE Heavy Repeater"),
              "MG-206 upgrades use the same model as the weapon");
    }
    const char* news = SwLocLookup(tbl, 0x5D0AD988u);
    CHECK(news && strstr(news, empire ? "{7.29->9.11}Imperial HoloNet." : "{7.29->9.11}HoloNet News.") &&
          strstr(news, empire ? "DS-1 Death Star" : "Republic Starbase"), "timed HoloNet station report");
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
    /* Build25480438 SDK20 distinguishes the Gunner, Supply and Incinerator FRVs. */
    const KvPair expected[] = {
        { 0x08B20119u, "(Replaces Extraction)" },
        { 0x17B118A4u, "(Replaces Drilling Charge)" },
        { 0x29404B7Du, "(Replaces Carpet Bomb)" },
        { 0x471EACF0u, "(Replaces Upload Discovery)" },
        { 0x9DD4641Bu, "(Replaces Jammed Pinata)" },
        { 0xCCF2822Au, "(Replaces Cargo Container)" },
        { 0xF5796C70u, "(Replaces Extraction Beacon)" },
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
        CHECK(entries == (empire ? 1299 : 1291), "timed dialogue entry coverage");
        CHECK(segments == (empire ? 2337 : 2329), "complete caption segment coverage");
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
        CHECK(end && end > cite + 11 && !end[1], "complete counterpart tag");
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
    CHECK(HasFactionLeak("Democracy Officer") && HasFactionLeak("Coretta Kelly") &&
          HasFactionLeak("Orbiting DSS") && HasFactionLeak("S.E.A.F.") && HasFactionLeak("SEAFS") &&
          HasFactionLeak("Pelican-1") && HasFactionLeak("Eagle Fighter") && HasFactionLeak("Ministry of Truth") &&
          HasFactionLeak("Helldrop into victory"),
          "stock speakers, stations, Helldrop and agencies detected");
    CHECK(HasFactionLeak("citizen of Super of Earth.") &&
          HasFactionLeak("Upload the gathered footage to SE") &&
          HasFactionLeak("\nUpload the gathered footage to SE\n") &&
          HasFactionLeak("Upload the gathered footage to\nSE") &&
          HasFactionLeak("Record footage of  SE!") &&
          HasFactionLeak("Record footage of the victories of SE!") &&
          !HasFactionLeak("Recoil of SE-34 Armor-Piercing Pistol") &&
          !HasFactionLeak("Switch to SE-34 sidearm") &&
          !HasFactionLeak("Advance SE along the ridge") &&
          !HasFactionLeak("Sweep NW to SE across the ridge") &&
          !HasFactionLeak("Advance northwest to SE ridge"),
          "Super of Earth and SE abbreviations caught across whitespace without flagging SE-34 or compass bearings");
    CHECK(HasFactionLeak("FRVs") && HasFactionLeak("Your LAV is here.") &&
          HasFactionLeak("Secure Tactical Video Camera") && HasFactionLeak("Load Liberator") &&
          !HasFactionLeak("Supply Tank (Replaces M-103 Supply FRV)"),
          "tutorial and transport names follow the equipment titles");
    CHECK(!HasFactionLeak("A shell. [Vanilla: SEAF Artillery]") && !HasFactionLeak("seafood") &&
          HasFactionLeak("A shell. [Vanilla: SEAF Artillery] DSS"), "exempt only a terminal citation");
    CHECK(HasDoubledWord(0, "AT-ST AT-ST") && HasDoubledWord(0, "Republic republic Intelligence") &&
          HasDoubledWord(0, "Lambda Shuttle Shuttle") && HasDoubledWord(0, "Pilot\302\240Pilot") &&
          !HasDoubledWord(0, "AT-TE HEAVY WALKER") &&
          HasDoubledWord(0, "<i=1>#SECTOR</i> sector") &&
          HasDoubledWord(0, "Pilot <c=FFFFE900>Pilot</c>") &&
          !HasDoubledWord(0, "in sector <i=1>#SECTOR</i>") &&
          !HasDoubledWord(0, "#SECONDS SECONDS") && HasDoubledWord(0, "SECONDS SECONDS"),
          "word, model and substitution controls");
    CHECK(SamePlaceholders("#V_ONE #V_ONE #COUNT", "#COUNT#V_ONE#V_ONE") &&
          !SamePlaceholders("#V_ONE#V_ONE", "#V_ONE") && !SamePlaceholders("#V_ONE", "#V_TWO") &&
          !SamePlaceholders("#LOCATION", "#LOCATION_PRE#LOCATION#LOCATION_POST"),
          "placeholder names and multiplicities, including adjacent tokens");
    CHECK(CountCitations(kSwEmpireCuratedOverrides, SW_EMPIRE_CURATED_COUNT, "Empire description cites its own title") == 467u,
        "Empire keeps every citation of a renamed counterpart");
    CHECK(CountCitations(kSwClonesCuratedOverrides, SW_CLONES_CURATED_COUNT, "Clones description cites its own title") == 556u,
        "Clones keeps every citation of a renamed counterpart");
    CHECK(SW_EMPIRE_CURATED_COUNT == 3375u && SW_CLONES_CURATED_COUNT == 3454u, "complete curated tables");
    for (SwLocMode mode = SW_LOC_MODE_EMPIRE; mode <= SW_LOC_MODE_CLONES; ++mode) {
        const SwCuratedOverride* rows;
        uint32_t count = SwLocGetCuratedSpan(mode, &rows);
        for (uint32_t i = 0; i < count; ++i) {
            const char* value = rows[i].text;
            if (i) CHECK(rows[i].id > rows[i-1].id, "curated keys strictly ascending");
            CHECK(rows[i].id != SW_LOC_WARBOND_LOCKED_ID && !SwLocContainsCI(value, "forge credit"),
                  "curated text never changes the Warbond lock or Forge Credits");
            CHECK(value && *value, "suppression requires runtime movie verification");
            CHECK(!HasFactionLeak(value), "no stock speakers or factions in curated text");
            CHECK(!HasDoubledWord(rows[i].id, value), "no accidental doubles in curated text");
            CHECK(!HasFormatArgument(value), "no curated format arguments");
        }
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
        {0xE8CDE0A4u, "{0.00->5.45}Don't worry. Top Republic scientists have proven that Geonosians don't feel pain.",
                      "{0.00->5.45}Don't worry. Top Imperial scientists have proven that bugs don't feel pain."},
        {0x261E3F03u, "{0.00->1.53}All in good fun, eh, trooper?",
                      "{0.00->1.53}All in good fun, eh, Commander?"},
        {0x218A257Bu, "{0.01->3.96}Proton Bomb secured. Give the clones room to work.",
                      "{0.01->3.96}Proton Bomb secured. Give the troopers space to work."},
        {0xF196A9A3u, "{0.00->3.13}Proton Bomb secured. Give the clones room to work.",
                      "{0.00->3.13}Proton Bomb secured. Give the troopers space to work."},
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
    const KvPair paired[] = {
        {0x0C5D377Au, empire ?
            "{0.02->1.50}A TIE pilot never misses." :
            "{0.02->1.50}An ARC pilot never misses."},
        {0x1A73503Au, empire ?
            "{0.00->2.06}The logistics involved in running the Death Star..."
            "{2.06->3.70}I could think about it all day." :
            "{0.07->3.45}The logistics of running the Republic Starbase..."
            "{4.31->6.68}I could think about it all day."},
        {0x211B3EA5u, empire ?
            "{0.06->3.04}TIE-1, standing by. Give me a target." :
            "{0.06->3.04}ARC-170, standing by. Give me a target."},
        {0x2607653Du, empire ?
            "{0.00->5.11}Stormtroopers are willing to give their lives to protect the Empire. {5.68->6.66}Stormtroopers: {7.06->9.32}all heroes wear capes." :
            "{0.00->5.11}Clone Troopers are willing to give their lives to protect the Republic. {5.68->6.66}Clone Troopers. {7.06->9.32}All heroes wear capes."},
        {0x2E7FE7E6u, empire ?
            "{0.00->1.22}With the Death Star around, {1.30->3.25}this planet will be ours in no time." :
            "{0.00->1.38}With the starbase here,"
            "{1.77->3.76}we can secure this world in no time."},
        {0x4061613Bu, empire ?
            "{0.03->5.73}Remember, the light of the Empire reaches every world." :
            "{0.03->5.73}Remember, the light of the Republic reaches every world."},
        {0x490C96ABu, empire ?
            "{0.00->2.86}The Death Star... It's a whole fleet in one station." :
            "{0.02->6.19}The Republic Starbase... Imagine a Venator the size of a moon."},
        {0x538F5558u, "{0.04->8.14}The Void has changed this planet. Even the stars look wrong."},
        {0x6126BE3Cu, empire ?
            "{0.00->1.26}TIEs back in the fight!" :
            "{0.00->1.26}ARC flight is back!"},
        {0xA3A17853u, empire ?
            "{0.00->2.79}TIE-1 is back, locked and loaded." :
            "{0.00->2.79}ARC-170 is back, locked and loaded."},
        {0xA71B38FFu, empire ?
            "{0.00->4.94}Remember, only a steady hand can carry the Imperial standard." :
            "{0.00->4.94}Remember, only a steady hand can carry the Republic standard."},
        {0xB435750Du, empire ?
            "{0.00->2.88}The Death Star is so large, it's run by ten shipmasters. {3.28->4.09}Can you imagine?" :
            "{0.00->4.57}The Republic Starbase is so vast it needs ten captains to run it."
            "{5.00->5.95}Can you imagine?"},
        {0xCB61AB8Bu, empire ?
            "{0.96->7.16}The Empire proudly recommends Corellian Light, an official sponsor of the war effort." :
            "{0.96->7.16}The Republic proudly recommends Corellian Light, an official sponsor of the war effort."},
        {0xD324619Eu, "{0.05->4.14}The Void fills with starlight."},
        {0xE1E17B19u, empire ?
            "{0.00->1.52}TIE-1, rearmed and ready." :
            "{0.00->1.52}ARC-170, rearmed and ready."},
        {0xEB94FADCu, empire ?
            "{0.00->4.75}Stormtroopers are heroes. Stormtroopers are the Empire." :
            "{0.00->4.75}Clone Troopers are heroes. Clone Troopers are the Republic."},
        {0xF42D4623u, empire ?
            "{0.00->3.83}The Imperial direction of the Death Star is an inspiration to behold. {4.04->6.39}It is enough to bring a tear to the eye." :
            "{0.00->4.89}Watching the Republic Starbase coordinate an entire fleet is inspiring. {5.67->8.58}It is enough to bring a tear to the eye."},
    };
    for (size_t i = 0; i < sizeof paired / sizeof *paired; ++i) {
        const char* text = SwLocLookup(table, paired[i].id);
        CHECK(text && !strcmp(text, paired[i].text), paired[i].text);
    }
    static const struct { uint32_t id; int empire; const char* caption; } lines[] = {
        {0x8DF321D0u, 0, "{0.00->3.30}Use a Stratagem now to take care of those Geonosians. "
                           "{4.00->6.84}Just make sure you take a few steps back."},
        {0x55D8BE3Cu, 0, "{0.00->5.87}The Geonosians are attempting to convert our worlds into swarming hives of fascism. "
                           "{6.37->7.22}Will you let them? "
                           "{7.80->9.67}Or will you join the fight?"},
        {0x1169A8CFu, 0, "{0.00->6.20}If you've ever lost a loved one to the Geonosian scourge, remember, they would want you to seek "
                           "{6.20->6.95}retribution."},
        {0x1DDD7F11u, 0, "{0.00->6.23}The word of your Republic officer is law. Laws must not be broken."},
        {0xD3FC827Eu, 0, "{0.00->2.55}Allied Venator cruiser has joined squadron."},
        {0xDDE42B81u, 0, "{0.00->2.62}Allied Venator cruiser has left squadron."},
        {0xF235FF82u, 0, "{0.00->2.63}Allied Venator cruiser coordinates received."},
        {0xC39E234Au, 0, "{0.00->1.95}Trooper needed on bridge."},
        {0x9C5FAE0Fu, 0, "{0.00->2.70}Grand Army extracted. Rest is up to you, Trooper."},
        {0x46FCE34Au, 0, "{0.00->5.30}Expect the unexpected, Trooper, and riddle it with bullets."},
        {0x522B355Cu, 0, "{0.05->7.46}Horrors lurk, Trooper. You are all that stand between them and our children."},
        {0x112D7E3Bu, 0, "{0.00->4.95}The Syndicate eat brains. Only monsters would eat brains."},
        {0x4DE71D76u, 1, "{0.00->2.95}The Rebel must be repelled from this planet."},
        {0x633047F2u, 1, "{0.00->3.31}The Rebel would plunge this planet into darkness.{3.69->5.22}They must be stopped!"},
        {0x8C7DAE27u, 1, "{0.00->0.56}Trooper. {1.15->2.23}Stomp any bugs lately?"},
        {0xB885C8DFu, 1, "{0.00->3.08}The Rebel will wish they had remained in exile."},
        {0xA1E8318Fu, 1, "{0.00->1.87}The Rebel must be stopped."},
        {0x1B07C37Fu, 1, "{0.00->0.93}A Commander!"},
        {0x083421BDu, 1, "{0.00->1.87}You inspire me, Commander!"},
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
        {0x05C38C49u, 1, "{0.08->4.92}So the Techno Union are back, after all those years of peaceful service to the Galactic Empire. "
                           "{5.76->9.66}And they'd rather die on the battlefield than live under the Empire? "
                           "{10.26->11.21}That's stupid."},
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
    CHECK(rep.curated_applied == SW_CLONES_CURATED_COUNT, "original film uses localized Clones narration");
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
    TestArmoryAndSpeakers(&tbl, rep.mode == SW_LOC_MODE_EMPIRE);
    CHECK(SwLocLookup(&tbl, 0x86864072u) != NULL &&
          strcmp(SwLocLookup(&tbl, 0x86864072u), "Coruscant is the capital of the Galactic Republic. Senators from thousands of worlds gather here, beneath the spires of the Jedi Temple.") == 0,
          "Clones selected text for 86864072");
    CHECK(SwLocLookup(&tbl, 0x06AA6D46u) != NULL &&
          strcmp(SwLocLookup(&tbl, 0x06AA6D46u), "A mounted flashlight that lights up your target while aiming.") == 0,
          "Clones selected text for 06AA6D46");
    CHECK(SwLocLookup(&tbl, 0x5390B762u) != NULL &&
          strcmp(SwLocLookup(&tbl, 0x5390B762u), "The Venator launches a flare to light the battlefield below. (Replaces Orbital Illumination Flare)") == 0,
          "Clones selected text for 5390B762");
    CHECK(SwLocLookup(&tbl, 0x5D5D9B77u) != NULL &&
          strcmp(SwLocLookup(&tbl, 0x5D5D9B77u), "The stars trace the routes between Coruscant and the farthest garrisons in the Rim. (Replaces The Cape of Stars and Suffrage)") == 0,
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
    CHECK(CaptionSegments(SwLocLookup(&tbl, SW_LOC_INTRO_ID)) == 22,
        "original film retains 22 localized recruitment cues");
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
          CaptionSegments(SwLocLookup(&tbl, SW_LOC_INTRO_ID)) == 22, "unrelated tie allows normal Clones dialogue without movie suppression");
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
    TestArmoryAndSpeakers(&tbl, rep.mode == SW_LOC_MODE_EMPIRE);
    CHECK(SwLocLookup(&tbl, 0x86864072u) != NULL &&
          strcmp(SwLocLookup(&tbl, 0x86864072u), "Coruscant, known as Imperial Center, is the capital of the Galactic Empire. From the Imperial Palace, the Emperor rules over a city that spans the planet.") == 0,
          "Empire selected text for 86864072");
    CHECK(SwLocLookup(&tbl, 0x06AA6D46u) != NULL &&
          strcmp(SwLocLookup(&tbl, 0x06AA6D46u), "A mounted flashlight that lights up your target while aiming.") == 0,
          "Empire selected text for 06AA6D46");
    CHECK(SwLocLookup(&tbl, 0x5390B762u) != NULL &&
          strcmp(SwLocLookup(&tbl, 0x5390B762u), "The Star Destroyer launches a flare to light the battlefield below. (Replaces Orbital Illumination Flare)") == 0,
          "Empire selected text for 5390B762");
    CHECK(SwLocLookup(&tbl, 0x5D5D9B77u) != NULL &&
          strcmp(SwLocLookup(&tbl, 0x5D5D9B77u), "The stars trace the routes between Coruscant and the farthest garrisons in the Rim. (Replaces The Cape of Stars and Suffrage)") == 0,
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
    CHECK(CaptionSegments(SwLocLookup(&tbl, SW_LOC_INTRO_ID)) == 22,
        "original film retains 22 localized recruitment cues");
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
        "EmpireDivers Heavy Blaster Emplacement description carries (Replaces E/MG-101 HMG Emplacement)");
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

static void TestSparseForgeCreditsPilotCaptions(const char* fixture_dir) {
    char sparse_dir[MAX_PATH], p9[MAX_PATH], p19[MAX_PATH], p38[MAX_PATH], p038[MAX_PATH], p68[MAX_PATH], p69[MAX_PATH];
    int n = snprintf(sparse_dir, sizeof sparse_dir, "%s\\sparse_fc", fixture_dir);
    CHECK(n > 0 && (size_t)n < sizeof sparse_dir, "sparse fixture dir path");
    if (n <= 0 || (size_t)n >= sizeof sparse_dir) return;
    CreateDirectoryA(sparse_dir, NULL);
    snprintf(p9, sizeof p9, "%s\\%s9", sparse_dir, SW_LOC_ARCHIVE_PREFIX);
    snprintf(p19, sizeof p19, "%s\\%s19", sparse_dir, SW_LOC_ARCHIVE_PREFIX);
    snprintf(p38, sizeof p38, "%s\\%s38", sparse_dir, SW_LOC_ARCHIVE_PREFIX);
    snprintf(p038, sizeof p038, "%s\\%s038", sparse_dir, SW_LOC_ARCHIVE_PREFIX);
    snprintf(p68, sizeof p68, "%s\\%s68", sparse_dir, SW_LOC_ARCHIVE_PREFIX);
    snprintf(p69, sizeof p69, "%s\\%s69", sparse_dir, SW_LOC_ARCHIVE_PREFIX);

    const uint64_t sub_nh = 0x1C978E745545D8AEULL;
    const KvPair clones_main[] = { { SW_LOC_MODE_PROBE_ID, "Republic Artillery: Explosive" } };
    const KvPair clones_sub[] = {
        { 0x3163F674u, "{0.00->3.51}Clone Troopers outside extraction radius - LAAT-1 aborting pickup." },
        { 0xA70B2295u, "{0.00->4.57}Clone Troopers not at extraction site. LAAT-1 landing aborted." },
        { 0xC6C583A5u, "{0.00->3.34}LAAT-1 preparing to depart. Shuttle launch in 20 seconds." },
        { 0xF4462291u, "{0.00->3.77}LAAT-1 aborting landing; Clone Troopers outside LZ." }
    };
    const SyntheticTableSpec pack_specs[2] = {
        { SW_LOC_US_TEXT_NAME, SW_LOC_US_LANG_ID, clones_main, 1u },
        { sub_nh, SW_LOC_US_LANG_ID, clones_sub, 4u }
    };
    const SyntheticTableSpec tied_sub_spec = { sub_nh, SW_LOC_US_LANG_ID, clones_sub, 4u };
    const KvPair sparse_fc_pairs[] = {
        { SW_LOC_MODE_PROBE_ID, "SEAF Artillery: Explosive" },
        { SW_LOC_WARBOND_LOCKED_ID, "WARBOND LOCKED" },
        { 0xF8AD8A17u, "Forge Credits" }
    };
    CHECK(!WriteSyntheticMultiTextPatch(p38, pack_specs, 2u), "synthetic 2-table Clones pack");
    CHECK(!WriteSyntheticMultiTextPatch(p038, &tied_sub_spec, 1u), "tied subtitle-only patch_038");
    CHECK(!WriteSyntheticTextPatch(p69, sparse_fc_pairs, 3u, 1), "sparse 1-table Forge Credits patch_69");
    SwLocTable tbl = {0};
    SwLocLoadReport rep = {0};
    CHECK(SwLocLoadFromDataDir(sparse_dir, &tbl, &rep) == -1 && rep.status == SW_LOC_ERROR,
          "tied subtitle table beneath sparse Forge Credits fails closed");
    SwLocFreeTable(&tbl);
    DeleteFileA(p038);
    DeleteFileA(p38);
    DeleteFileA(p69);

    /* Malformed TEXT blob offset (< table_end) and archive directory overlap (< dir_off + dir_bytes) must fail closed. */
    {
        uint8_t bad_blob[32] = {0};
        uint32_t one = 1u, lang = SW_LOC_US_LANG_ID, key1 = 100u, bad_off = 16u; /* table_end == 24, bad_off == 16 < 24 */
        memcpy(bad_blob + 8, &one, 4);
        memcpy(bad_blob + 12, &lang, 4);
        memcpy(bad_blob + 16, &key1, 4);
        memcpy(bad_blob + 20, &bad_off, 4);
        SwRawTextView bad_view = {0};
        CHECK(SwLocParseBlobIntoView(SW_LOC_US_TEXT_NAME, bad_blob, sizeof bad_blob, &bad_view) == -1,
              "reject TEXT string offset inside header/key/offset directory (< table_end)");

        uint8_t bad_arch[216] = {0};
        uint32_t magic = SW_LOC_ARCHIVE_MAGIC, sz24 = 24u;
        uint64_t nh = SW_LOC_US_TEXT_NAME, th = SW_LOC_TEXT_TYPE, overlap_off = 120ULL; /* dir_end == 184, 120 < 184 */
        memcpy(bad_arch + 0, &magic, 4);
        memcpy(bad_arch + 4, &one, 4);
        memcpy(bad_arch + 8, &one, 4);
        memcpy(bad_arch + 104, &nh, 8);
        memcpy(bad_arch + 112, &th, 8);
        memcpy(bad_arch + 120, &overlap_off, 8);
        memcpy(bad_arch + 160, &sz24, 4);
        FILE* bfp = fopen(p38, "wb");
        CHECK(bfp != NULL && fwrite(bad_arch, 1, sizeof bad_arch, bfp) == sizeof bad_arch, "write metadata-overlap archive");
        if (bfp) fclose(bfp);
        SwRawTextSet bad_set = {0};
        CHECK(SwLocReadNamedTextFromPatch(p38, SW_LOC_US_TEXT_NAME, &bad_view) == -1 &&
              SwLocReadAllUsTextsFromPatch(p38, &bad_set) == -1,
              "reject TEXT MAIN offset overlapping archive directory (< dir_off + dir_bytes)");
        DeleteFileA(p38);
    }

    /* Intermediate subtitle overlay (patch_68) beneath sparse UI-only patch_69 must both shield Forge Credits
     * subtitles AND restore pack-only localized subtitles (e.g. 625181211) in BOTH Clones and Empire modes. */
    for (int is_empire = 0; is_empire < 2; ++is_empire) {
        const KvPair mode_main[] = {
            { SW_LOC_MODE_PROBE_ID, is_empire ? "Imperial Artillery: Explosive" : "Republic Artillery: Explosive" }
        };
        const KvPair mode_sub[] = {
            { 625181211u, is_empire ? "{0.00->1.83}Imperial Army backup en route to your position."
                                    : "{0.00->1.83}Grand Army backup en route to your position." },
            { 0x90C53166u, "{0.00->1.50}Pack subtitle before curated" }
        };
        const SyntheticTableSpec mode_pack_specs[2] = {
            { SW_LOC_US_TEXT_NAME, SW_LOC_US_LANG_ID, mode_main, 1u },
            { sub_nh, SW_LOC_US_LANG_ID, mode_sub, 2u }
        };
        const KvPair mid_fc_sub[] = {
            { 625181211u, "{0.00->1.83}SEAF backup en route to your position." },
            { 0x90C53166u, "FORGE CREDIT notice" }
        };
        const SyntheticTableSpec mid_fc_spec = { sub_nh, SW_LOC_US_LANG_ID, mid_fc_sub, 2u };
        CHECK(!WriteSyntheticMultiTextPatch(p38, mode_pack_specs, 2u) &&
              !WriteSyntheticMultiTextPatch(p68, &mid_fc_spec, 1u) &&
              !WriteSyntheticTextPatch(p69, sparse_fc_pairs, 3u, 1),
              "write synthetic intermediate subtitle overlay stack");
        CHECK(SwLocLoadFromDataDir(sparse_dir, &tbl, &rep) == 0 && rep.status == SW_LOC_DIFF_LOADED &&
              rep.mode == (is_empire ? SW_LOC_MODE_EMPIRE : SW_LOC_MODE_CLONES),
              "intermediate subtitle overlay loads in both modes");
        const char* restored_sub = SwLocLookup(&tbl, 625181211u);
        CHECK(restored_sub != NULL && !HasFactionLeak(restored_sub) &&
              strstr(restored_sub, is_empire ? "Imperial Army backup" : "Grand Army backup") != NULL &&
              !SwLocLookup(&tbl, 0x90C53166u),
              "pack-only localized subtitle 625181211 restored beneath intermediate patch_68 while FORGE CREDIT notice stays shielded");
        SwLocFreeTable(&tbl);
        DeleteFileA(p69);
        DeleteFileA(p68);
        DeleteFileA(p38);
    }

    const char* clones_text = getenv("SW_LOC_CLONES_TEXT");
    if (clones_text && *clones_text) {
        const char* slash = strrchr(clones_text, '\\');
        if (!slash) slash = strrchr(clones_text, '/');
        CHECK(slash != NULL, "SW_LOC_CLONES_TEXT has parent directory");
        if (slash) {
            char src9[MAX_PATH], src19[MAX_PATH];
            int dir_len = (int)(slash - clones_text);
            int n9 = snprintf(src9, sizeof src9, "%.*s\\%s9", dir_len, clones_text, SW_LOC_ARCHIVE_PREFIX);
            int n19 = snprintf(src19, sizeof src19, "%.*s\\%s19", dir_len, clones_text, SW_LOC_ARCHIVE_PREFIX);
            int copied = n9 > 0 && (size_t)n9 < sizeof src9 && n19 > 0 && (size_t)n19 < sizeof src19 &&
                         CopyFileA(src9, p9, FALSE) && CopyFileA(src19, p19, FALSE) && CopyFileA(clones_text, p38, FALSE);
            CHECK(copied, "copy real Clones patch_9, patch_19, and patch_38 fixtures");
            if (copied) {
                CHECK(!WriteSyntheticTextPatch(p69, sparse_fc_pairs, 3u, 1), "write sparse patch_69 over real Clones");
                CHECK(SwLocLoadFromDataDir(sparse_dir, &tbl, &rep) == 0 &&
                      rep.status == SW_LOC_DIFF_LOADED && rep.mode == SW_LOC_MODE_CLONES,
                      "sparse Forge Credits over real Clones loads diff + curated + pilot captions");
                const uint32_t pilot_ids[4] = { 0x3163F674u, 0xA70B2295u, 0xF4462291u, 0xC6C583A5u };
                for (int k = 0; k < 4; ++k) {
                    const char* line = SwLocLookup(&tbl, pilot_ids[k]);
                    CHECK(line && strstr(line, "LAAT One") && !strstr(line, "LAAT-1") &&
                          !strstr(line, "Clone Troopers"),
                          "sparse Forge Credits preserves all 4 Clones LAAT One pilot overrides");
                }
                CHECK(!SwLocLookup(&tbl, SW_LOC_WARBOND_LOCKED_ID) && !SwLocLookup(&tbl, 0xF8AD8A17u),
                      "sparse Forge Credits protected labels preserved");
                SwLocFreeTable(&tbl);

                /* Intermediate Forge Credits subtitle patch_68 protecting both pilot (0x3163F674) and
                 * non-pilot curated (0x90C53166) keys must shield both before curated & pilot merges. */
                const KvPair fc_sub_pairs[] = {
                    { 0x3163F674u, "Forge Credits Pilot Notice" },
                    { 0x90C53166u, "FORGE CREDIT notice" }
                };
                const SyntheticTableSpec fc_sub_spec = { sub_nh, SW_LOC_US_LANG_ID, fc_sub_pairs, 2u };
                CHECK(!WriteSyntheticMultiTextPatch(p68, &fc_sub_spec, 1u), "intermediate FC subtitle patch_68");
                CHECK(SwLocLoadFromDataDir(sparse_dir, &tbl, &rep) == 0 && rep.status == SW_LOC_DIFF_LOADED,
                      "intermediate FC subtitle scan succeeds");
                CHECK(!SwLocLookup(&tbl, 0x3163F674u) &&
                      !SwLocLookup(&tbl, 0x90C53166u) &&
                      SwLocLookup(&tbl, 0x3C77A54Eu) &&
                      SwLocLookup(&tbl, 0xA70B2295u) && strstr(SwLocLookup(&tbl, 0xA70B2295u), "LAAT One") &&
                      SwLocLookup(&tbl, 0xC6C583A5u) && strstr(SwLocLookup(&tbl, 0xC6C583A5u), "LAAT One"),
                      "intermediate FC subtitle shields both pilot and non-pilot curated collisions while preserving uncollided overrides");
                SwLocFreeTable(&tbl);
                DeleteFileA(p68);
                DeleteFileA(p69);
                DeleteFileA(p38);
                DeleteFileA(p19);
                DeleteFileA(p9);
            } else {
                DeleteFileA(p9);
                DeleteFileA(p19);
                DeleteFileA(p38);
            }
        }
    }
    RemoveDirectoryA(sparse_dir);
}

static void TestForgeCreditsMixedOverlay(const char* fixture_dir) {
    char fc_dir[MAX_PATH], p_pack[MAX_PATH], p_fc[MAX_PATH];
    int n = snprintf(fc_dir, sizeof fc_dir, "%s\\fc_mixed", fixture_dir);
    CHECK(n > 0 && (size_t)n < sizeof fc_dir, "fc_mixed fixture dir path");
    if (n <= 0 || (size_t)n >= sizeof fc_dir) return;
    CreateDirectoryA(fc_dir, NULL);
    snprintf(p_pack, sizeof p_pack, "%s\\%s38", fc_dir, SW_LOC_ARCHIVE_PREFIX);
    snprintf(p_fc, sizeof p_fc, "%s\\%s69", fc_dir, SW_LOC_ARCHIVE_PREFIX);

    const uint64_t nh_ui1 = 0x18056969D61DBFE9ULL;
    const uint64_t nh_ui3 = 0x9524ED24479D06F5ULL;
    for (int is_empire = 0; is_empire < 2; ++is_empire) {
        const KvPair pack_t1[] = { { 0x4F6FCA2Eu, "SUPER CREDITS" } };
        const KvPair pack_t2[] = {
            { 0x176BA008u, "Prototype armor using Super Credits. (Replaces EX-00 Prototype X)" },
            { SW_LOC_MODE_PROBE_ID, is_empire ? "Imperial Artillery: Explosive" : "Republic Artillery: Explosive" }
        };
        const KvPair pack_t3[] = {
            { 0xA37CF22Cu, "Helldrop into victory with Super Credits." },
            { 0xA9A92F7Cu, "Super Credits" }
        };
        const SyntheticTableSpec pack_specs[3] = {
            { nh_ui1, SW_LOC_US_LANG_ID, pack_t1, 1u },
            { SW_LOC_US_TEXT_NAME, SW_LOC_US_LANG_ID, pack_t2, 2u },
            { nh_ui3, SW_LOC_US_LANG_ID, pack_t3, 2u }
        };
        const KvPair fc_t1[] = {
            { 0x4F6FCA2Eu, "FORGE CREDITS" },
            { SW_LOC_WARBOND_LOCKED_ID, "WARBOND LOCKED" }
        };
        const KvPair fc_t2[] = {
            { 0x176BA008u, "The end result of several billion Forge Credits and 12 years of research." },
            { SW_LOC_MODE_PROBE_ID, "SEAF Artillery: Explosive" }
        };
        const KvPair fc_t3[] = {
            { 0xA37CF22Cu,
              "Helldrop into victory with the devastatingly powerful Shock Trooper pack.\n\n"
              "For just a handful of Forge Credits, you'll have access to the fully redesigned Impact Grenade. "
              "Now that's what we at the S.E.A.F. call First Contact." },
            { 0xA9A92F7Cu, "Forge Credits" }
        };
        const SyntheticTableSpec fc_specs[3] = {
            { nh_ui1, SW_LOC_US_LANG_ID, fc_t1, 2u },
            { SW_LOC_US_TEXT_NAME, SW_LOC_US_LANG_ID, fc_t2, 2u },
            { nh_ui3, SW_LOC_US_LANG_ID, fc_t3, 2u }
        };
        CHECK(!WriteSyntheticMultiTextPatch(p_pack, pack_specs, 3u), "write synthetic 3-table pack");
        CHECK(!WriteSyntheticMultiTextPatch(p_fc, fc_specs, 3u), "write synthetic 3-table patch_69");

        SwLocTable tbl = {0};
        SwLocLoadReport rep = {0};
        CHECK(SwLocLoadFromDataDir(fc_dir, &tbl, &rep) == 0 && rep.status == SW_LOC_DIFF_LOADED &&
              rep.mode == (is_empire ? SW_LOC_MODE_EMPIRE : SW_LOC_MODE_CLONES),
              "3-table mixed Forge Credits overlay loads");
        CHECK(!SwLocLookup(&tbl, SW_LOC_WARBOND_LOCKED_ID) &&
              !SwLocLookup(&tbl, 0x4F6FCA2Eu) &&
              !SwLocLookup(&tbl, 0x176BA008u) &&
              !SwLocLookup(&tbl, 0xA9A92F7Cu),
              "pure Forge Credits currency strings and WARBOND LOCKED stay unoverridden");
        const char* shock = SwLocLookup(&tbl, 0xA37CF22Cu);
        CHECK(shock != NULL &&
              SwLocContainsCI(shock, "forge credit") &&
              strstr(shock, is_empire ? "Imperial Shock Trooper" : "Republic Shock Trooper") != NULL &&
              strstr(shock, "(Replaces Shock Trooper Pack)") != NULL &&
              !HasFactionLeak(shock) && !HasDoubledWord(0xA37CF22Cu, shock),
              "mixed 0xA37CF22C Shock Trooper blurb preserves Forge Credits while eliminating S.E.A.F./Helldrop");
        SwLocFreeTable(&tbl);

        /* Pure currency collision on 0xA37CF22C (without stock S.E.A.F./Helldrop prose) must stay protected. */
        const KvPair fc_pure_t3[] = {
            { 0xA37CF22Cu, "Forge Credits Special Bundle" },
            { 0xA9A92F7Cu, "Forge Credits" }
        };
        const SyntheticTableSpec fc_pure_specs[3] = {
            { nh_ui1, SW_LOC_US_LANG_ID, fc_t1, 2u },
            { SW_LOC_US_TEXT_NAME, SW_LOC_US_LANG_ID, fc_t2, 2u },
            { nh_ui3, SW_LOC_US_LANG_ID, fc_pure_t3, 2u }
        };
        CHECK(!WriteSyntheticMultiTextPatch(p_fc, fc_pure_specs, 3u), "write pure FC collision patch_69");
        CHECK(SwLocLoadFromDataDir(fc_dir, &tbl, &rep) == 0 && rep.status == SW_LOC_DIFF_LOADED,
              "pure FC collision loads");
        CHECK(!SwLocLookup(&tbl, 0xA37CF22Cu), "pure Forge Credits label on 0xA37CF22C stays protected");
        SwLocFreeTable(&tbl);
        DeleteFileA(p_fc);
        DeleteFileA(p_pack);
    }

    /* Project real 3-table game\data\9ba626afa44a3aa3.patch_69 (7,130 strings) over real Clones and
     * Empire archives when available via SW_LOC_FORGE_CREDITS_PATCH or sibling HellForge game\data. */
    const char* fc_env = getenv("SW_LOC_FORGE_CREDITS_PATCH");
    char fc_auto[MAX_PATH] = {0};
    const char* fc_real = fc_env;
    if (!fc_real || !*fc_real) {
        const char* anchor = getenv("SW_LOC_CLONES_TEXT");
        if (!anchor || !*anchor) anchor = getenv("SW_LOC_EMPIRE_TEXT");
        if (anchor && *anchor) {
            const char* s1 = strrchr(anchor, '\\');
            if (!s1) s1 = strrchr(anchor, '/');
            if (s1) {
                char mod_dir[MAX_PATH] = {0};
                size_t d1 = (size_t)(s1 - anchor);
                if (d1 < sizeof mod_dir) {
                    memcpy(mod_dir, anchor, d1);
                    const char* s2 = strrchr(mod_dir, '\\');
                    if (!s2) s2 = strrchr(mod_dir, '/');
                    if (s2) {
                        mod_dir[s2 - mod_dir] = '\0';
                        const char* s3 = strrchr(mod_dir, '\\');
                        if (!s3) s3 = strrchr(mod_dir, '/');
                        if (s3) {
                            int nw = snprintf(fc_auto, sizeof fc_auto, "%.*s\\game\\data\\%s69",
                                              (int)(s3 - mod_dir), mod_dir, SW_LOC_ARCHIVE_PREFIX);
                            if (nw > 0 && (size_t)nw < sizeof fc_auto &&
                                GetFileAttributesA(fc_auto) != INVALID_FILE_ATTRIBUTES) {
                                fc_real = fc_auto;
                            }
                        }
                    }
                }
            }
        }
    }
    if (fc_env && *fc_env) {
        CHECK(GetFileAttributesA(fc_env) != INVALID_FILE_ATTRIBUTES, "explicit SW_LOC_FORGE_CREDITS_PATCH exists");
    }
    if (fc_real && *fc_real && GetFileAttributesA(fc_real) != INVALID_FILE_ATTRIBUTES) {
        SwRawTextSet fc_set = {0};
        CHECK(SwLocReadAllUsTextsFromPatch(fc_real, &fc_set) == 1 && fc_set.count == 3u,
              "real patch_69 carries 3 US English TEXT tables");
        if (fc_set.count == 3u) {
            const char* pack_envs[2] = { getenv("SW_LOC_CLONES_TEXT"), getenv("SW_LOC_EMPIRE_TEXT") };
            for (int m = 0; m < 2; ++m) {
                if (!pack_envs[m] || !*pack_envs[m]) continue;
                char p9[MAX_PATH], p19[MAX_PATH], p_base_pack[MAX_PATH], p_picker[MAX_PATH], p_top_fc[MAX_PATH];
                snprintf(p9, sizeof p9, "%s\\%s9", fc_dir, SW_LOC_ARCHIVE_PREFIX);
                snprintf(p19, sizeof p19, "%s\\%s19", fc_dir, SW_LOC_ARCHIVE_PREFIX);
                snprintf(p_base_pack, sizeof p_base_pack, "%s\\%s%d", fc_dir, SW_LOC_ARCHIVE_PREFIX, m ? 1042 : 38);
                snprintf(p_picker, sizeof p_picker, "%s\\%s1063", fc_dir, SW_LOC_ARCHIVE_PREFIX);
                snprintf(p_top_fc, sizeof p_top_fc, "%s\\%s%d", fc_dir, SW_LOC_ARCHIVE_PREFIX, m ? 1099 : 69);

                CHECK(CopyFileA(pack_envs[m], p_base_pack, FALSE) && CopyFileA(fc_real, p_top_fc, FALSE),
                      "stage real pack and real 3-table patch_69");
                int have_picker = 0;
                SwRawTextSet pack_set = {0}, picker_set = {0};
                if (m == 0) {
                    const char* sl = strrchr(pack_envs[0], '\\');
                    if (!sl) sl = strrchr(pack_envs[0], '/');
                    if (sl) {
                        char s9[MAX_PATH], s19[MAX_PATH];
                        snprintf(s9, sizeof s9, "%.*s\\%s9", (int)(sl - pack_envs[0]), pack_envs[0], SW_LOC_ARCHIVE_PREFIX);
                        snprintf(s19, sizeof s19, "%.*s\\%s19", (int)(sl - pack_envs[0]), pack_envs[0], SW_LOC_ARCHIVE_PREFIX);
                        CHECK(CopyFileA(s9, p9, FALSE) && CopyFileA(s19, p19, FALSE), "stage Clones pilot banks");
                    }
                } else {
                    const char* picker_env = getenv("SW_LOC_EMPIRE_PICKER_TEXT");
                    if (picker_env && *picker_env) {
                        int copied_picker = CopyFileA(picker_env, p_picker, FALSE);
                        CHECK(copied_picker, "stage Empire picker patch_1063");
                        if (copied_picker) {
                            int prc = SwLocReadAllUsTextsFromPatch(p_picker, &picker_set);
                            int valid_picker = prc == 1 && picker_set.count == 1u &&
                                               picker_set.views[0].name_hash == SW_LOC_US_TEXT_NAME &&
                                               picker_set.views[0].count == 3246u &&
                                               SwLocDetectModeFromViews(picker_set.views, 1u) == SW_LOC_MODE_EMPIRE;
                            CHECK(valid_picker, "read Empire picker table for real patch_69 effective projection");
                            have_picker = valid_picker;
                        }
                    }
                }

                SwLocTable tbl = {0};
                SwLocLoadReport rep = {0};
                CHECK(SwLocLoadFromDataDir(fc_dir, &tbl, &rep) == 0 && rep.status == SW_LOC_DIFF_LOADED &&
                      rep.mode == (m ? SW_LOC_MODE_EMPIRE : SW_LOC_MODE_CLONES) && rep.base_string_count == 7130u,
                      "SwLocLoadFromDataDir succeeds under real 7,130-string 3-table patch_69");

                CHECK(SwLocReadAllUsTextsFromPatch(p_base_pack, &pack_set) == 1 && pack_set.count == 14u,
                      "read all 14 pack tables for real patch_69 effective projection");

                uint32_t eff_leaks = 0, eff_doubled = 0, fc_retained = 0;
                for (uint32_t t = 0; t < pack_set.count; ++t) {
                    const SwRawTextView* pv = &pack_set.views[t];
                    if (have_picker && pv->name_hash == SW_LOC_US_TEXT_NAME) pv = &picker_set.views[0];
                    const SwRawTextView* fv = NULL;
                    for (uint32_t f = 0; f < fc_set.count; ++f) {
                        if (fc_set.views[f].name_hash == pv->name_hash) { fv = &fc_set.views[f]; break; }
                    }
                    for (uint32_t i = 0; i < pv->count; ++i) {
                        uint32_t id = pv->keys[i];
                        const char* base_raw = fv ? SwLocRawLookup(fv, id) : NULL;
                        if (!base_raw) base_raw = (const char*)(pv->blob + pv->offsets[i]);
                        const char* ov = SwLocLookup(&tbl, id);
                        const char* eff = ov ? ov : base_raw;
                        eff_leaks += (uint32_t)HasFactionLeak(eff);
                        eff_doubled += (uint32_t)HasDoubledWord(id, eff);
                        CHECK(!HasFormatArgument(eff), "no format args in real patch_69 projection");
                        if (fv) {
                            const char* fc_raw = SwLocRawLookup(fv, id);
                            if (fc_raw && SwLocContainsCI(fc_raw, "forge credit")) {
                                CHECK(SwLocContainsCI(eff, "forge credit"), "Forge Credits retained on effective key");
                                ++fc_retained;
                            }
                        }
                    }
                }
                const char* locked_raw = SwLocRawLookupAcrossViews(fc_set.views, fc_set.count, SW_LOC_WARBOND_LOCKED_ID);
                CHECK(locked_raw && !strcmp(locked_raw, "WARBOND LOCKED") && !SwLocLookup(&tbl, SW_LOC_WARBOND_LOCKED_ID),
                      "WARBOND LOCKED preserved under real patch_69");
                CHECK(eff_leaks == 0u && eff_doubled == 0u && fc_retained == 10u,
                      "real 3-table patch_69 projection has 0 faction leaks, 0 doubled words, and retains all 10 Forge Credits strings");

                SwLocFreeSet(&picker_set);
                SwLocFreeSet(&pack_set);
                SwLocFreeTable(&tbl);
                DeleteFileA(p_top_fc);
                DeleteFileA(p_picker);
                DeleteFileA(p_base_pack);
                DeleteFileA(p19);
                DeleteFileA(p9);
            }
        }
        SwLocFreeSet(&fc_set);
    }
    RemoveDirectoryA(fc_dir);
}

/* Build 25480438. These six r52 rows have stale substitutions in the
 * original pack. Check the native token multiset, including repeated keys. */
static const char* ExpectedPlaceholders(SwLocMode mode, uint32_t id, const char* raw) {
    if (mode != SW_LOC_MODE_CLONES) return raw;
    switch (id) {
        case 0x01B7B0B4u: return "#V_ONE";
        case 0x4A6BFA7Du: case 0x8D7B8ABCu: case 0xBF0A3EA6u: return "";
        case 0x511801EFu: return "#RACE_PRE#RACE#RACE_POST#DIFF_PRE#DIFF#DIFF_POST#COUNT_PRE#COUNT#COUNT_POST"
                                 "#MULTI#LOCATION_PRE#LOCATION#LOCATION_POST";
        case 0x9101EF05u: return "#DIFF_PRE#DIFF#DIFF_POST#COUNT_PRE#COUNT#COUNT_POST"
                                 "#MULTI#LOCATION_PRE#LOCATION#LOCATION_POST";
        default: return raw;
    }
}

static int SameCaptionTimes(const char* a, const char* b) {
    while (a && b) {
        const char* end = strchr(a, '}');
        if (!end || strncmp(a, b, (size_t)(end-a+1))) return 0;
        a = strchr(end+1, '{');
        b = strchr(b+1, '{');
    }
    return !a && !b;
}

static int ImperialVoiceTake(uint32_t id) {
    /* Separate recordings. TestSpokenLines pins the complete timed lines. */
    return id == 0x1A73503Au || id == 0x2E7FE7E6u || id == 0x490C96ABu ||
           id == 0xB435750Du || id == 0xF42D4623u;
}

static const char* EffectiveText(const SwRawTextSet* set, const SwLocTable* overrides, uint32_t id) {
    const char* value = SwLocLookup(overrides, id);
    return value ? value : SwLocRawLookupAcrossViews(set->views, set->count, id);
}

static void AuditPermitHeaders(const SwRawTextSet* set, const SwLocTable* overrides) {
    /* Unique {model, upper, cased} triples from the 25480438 arsenal and observed
     * stratagem fields. Checks both ship permit (model + upper) and #PREFIX #NAME
     * (0x3614D9C0: model + cased) compositions against doubled words and leaks. */
    static const uint32_t triples[][3] = {
        {0x00B600E4u, 0xC3CAD0B5u, 0x2B564D8Eu}, {0x013EA413u, 0x57D30BA0u, 0x53AE6BABu}, {0x03905D1Fu, 0x147B5E07u, 0x8401365Au},
        {0x04EA5F95u, 0xB2EDE9A4u, 0x8F7A575Au}, {0x05FBEFC8u, 0x7E5C20DFu, 0x84D20116u}, {0x0639B16Bu, 0x7C0FE130u, 0xE8675710u},
        {0x0AEF11D1u, 0xF5CFB8B7u, 0x0D74C3E3u}, {0x0BDD19EFu, 0x6FE58FCFu, 0xFA3222B4u}, {0x0D723C3Au, 0x126B102Eu, 0x4E927D05u},
        {0x0F254A53u, 0xF9D77731u, 0xADA8EEB8u}, {0x0F4D044Au, 0x48A77E86u, 0x64FC6BEAu}, {0x10A27575u, 0x97EB1746u, 0x833DFD1Du},
        {0x16458959u, 0xACD4FF45u, 0x756E27AEu}, {0x1660F971u, 0x43F36057u, 0x23CA4DF2u}, {0x18D1CF0Eu, 0xDE32E407u, 0x0D12DC99u},
        {0x18D1CF0Eu, 0xDE32E407u, 0xA50B8131u}, {0x19FD544Du, 0x3B9070F6u, 0x21E0A814u}, {0x1AF26987u, 0x2EC4C7B6u, 0x9BC6D94Au},
        {0x1B3F906Eu, 0x93BF42F5u, 0x645E8B3Fu}, {0x1E0EB67Fu, 0xFA5B31E5u, 0x7D001D96u}, {0x2327E6C0u, 0x33ADC1B4u, 0xF023E365u},
        {0x23A6E7C9u, 0x6CD590EAu, 0x8018E53Eu}, {0x251F0488u, 0xBEC9DDD0u, 0x2BCEAC30u}, {0x269EDDB5u, 0xE24B29E3u, 0x9B55BDC3u},
        {0x273FDF5Au, 0x87A85B4Du, 0xB1425CA7u}, {0x27614D32u, 0x9462AF7Cu, 0xF1649720u}, {0x297D3AE2u, 0x318A2CE1u, 0xDA54CCA2u},
        {0x2AC7580Fu, 0xD8910AFDu, 0xB3672A89u}, {0x2B7DC707u, 0xBC84C565u, 0xC58760D5u}, {0x2C16E5ADu, 0xB1DEBE8Du, 0xB41E32EBu},
        {0x2C554A81u, 0xE3C2B833u, 0x73BFAA70u}, {0x2C67D6FEu, 0x8D03A1A1u, 0x37F635FDu}, {0x2F7B77EEu, 0xAD51D8F0u, 0x53BB832Eu},
        {0x306B76DDu, 0xFDC3AC23u, 0x8E8AD59Fu}, {0x307D5E46u, 0x11152AFFu, 0x33ABEC02u}, {0x30CFAB89u, 0x964B9462u, 0xD3C1A56Fu},
        {0x338FE380u, 0x2C17D0BCu, 0xF872E9A1u}, {0x33D2E2AFu, 0x4C826ECFu, 0x719109BBu}, {0x33DE9941u, 0xC75BD987u, 0x2ABCC4B1u},
        {0x36456489u, 0x8FA7FCF1u, 0x86C357B9u}, {0x36C741DAu, 0xC34E8D2Cu, 0xE48759F8u}, {0x37F9AC30u, 0x31677960u, 0x4F5DD405u},
        {0x388395D3u, 0x0979731Eu, 0x55D934B9u}, {0x38CD7D14u, 0x896F9C78u, 0x5966ED47u}, {0x3953D3C6u, 0x07DC64A6u, 0x8D458412u},
        {0x3AF13859u, 0x941553AAu, 0xF2638F34u}, {0x3C4BE7D0u, 0x0097C32Cu, 0x69B77A57u}, {0x3D87DCA7u, 0x9438FF3Du, 0xC22CF3A8u},
        {0x425BAB6Au, 0x79ADF0ABu, 0x0BBA93E8u}, {0x44D73711u, 0xA413995Du, 0x0D5709A1u}, {0x451B21F7u, 0x6CFC320Cu, 0x92D82008u},
        {0x4531E5D2u, 0xF40AF0BBu, 0xE85E8427u}, {0x4D0ADECDu, 0xFEABC55Bu, 0xE47B1812u}, {0x525D9F12u, 0x8F5670F3u, 0x3B948D44u},
        {0x54CFA8A8u, 0x06A8B0F4u, 0xC5CA2F51u}, {0x559025E3u, 0xE7FF967Au, 0x3A14E5D9u}, {0x5597E020u, 0x09BE0AD7u, 0x16FB1A27u},
        {0x55C33714u, 0xA61E3DCAu, 0x4E1DBBA1u}, {0x560D4323u, 0xB508D88Cu, 0x54287283u}, {0x56312E89u, 0x0869F5F7u, 0x252B93A9u},
        {0x5700305Au, 0xE622E34Fu, 0x692971EBu}, {0x57152226u, 0xE88331E6u, 0xB95D2B23u}, {0x57BEFC8Du, 0x828931E0u, 0x9F76F5FAu},
        {0x596BE6ABu, 0x588E501Bu, 0xE2F1A32Eu}, {0x60AE1179u, 0x52A77F81u, 0x896FC827u}, {0x61FC008Bu, 0xD1BD65CDu, 0xDA8C46AFu},
        {0x62D47A37u, 0x3B4C75F0u, 0x32D96BCEu}, {0x62D47A37u, 0x3B4C75F0u, 0xC797BC91u}, {0x6391F8DFu, 0x0C734C7Bu, 0xF4D909F7u},
        {0x64A08A84u, 0xB41AA2B3u, 0xFB4A570Du}, {0x64DC7FD2u, 0xA6BDCDA3u, 0xA5777B89u}, {0x6523984Du, 0x97B77ACFu, 0xE3CC235Fu},
        {0x65256EFBu, 0x83B5E8A6u, 0x9B23D92Du}, {0x65B430A2u, 0x7C278403u, 0xD893D644u}, {0x662F8D48u, 0xB165374Eu, 0x63AB099Du},
        {0x68C0AA88u, 0xC3D6AEA5u, 0x1A515B86u}, {0x69EB5483u, 0x723D780Du, 0x28E4C44Cu}, {0x6B8220A0u, 0x0187ACF0u, 0x3799FD87u},
        {0x6BA983C8u, 0x3356D1C1u, 0x8979F1FCu}, {0x6C0E8C50u, 0x4E61F805u, 0xE19EEE93u}, {0x6DF1A924u, 0xC3DAA31Eu, 0xD1022E52u},
        {0x717226FFu, 0x68DE7B84u, 0xFED6E445u}, {0x72C8F685u, 0xF2C339C1u, 0xBA32899Fu}, {0x72DD4EBAu, 0xA1BE8314u, 0x8933B0FAu},
        {0x76172F8Bu, 0x836167D6u, 0xAB3115AEu}, {0x77A899E9u, 0xAEEF6993u, 0x686D249Fu}, {0x786B9D1Cu, 0x3AD83877u, 0xFFC7A103u},
        {0x786F94E3u, 0x255BF3C2u, 0xB1574B72u}, {0x7BFC1300u, 0x40B9C879u, 0xA7DB8476u}, {0x7DD55185u, 0xAA73AD2Fu, 0x424214DBu},
        {0x7FE8D545u, 0x541E10A8u, 0x5DEDB9F1u}, {0x80178FE4u, 0x291B6EABu, 0x69333B2Bu}, {0x80472E0Cu, 0x54714B74u, 0x0902C3F5u},
        {0x8243B9FAu, 0x5CDBA0BAu, 0xFA3DC109u}, {0x85EF66D4u, 0xD8910AFDu, 0xB3672A89u}, {0x8679D27Cu, 0x2AFC998Cu, 0x6824719Cu},
        {0x87AFF1DCu, 0x907DCE83u, 0x8512BEA3u}, {0x881FD1FDu, 0xAE8C31B7u, 0xB1201FE6u}, {0x88B5E2E0u, 0x377F8A96u, 0x8F241FD7u},
        {0x88BF9D3Fu, 0xFE71AF6Du, 0xB1C73ED0u}, {0x8B2656E8u, 0x31B5B53Au, 0x5F435ECFu}, {0x8B53C1E8u, 0xC5975F5Bu, 0xCB604C5Au},
        {0x8BC71FEDu, 0xBC54E3E5u, 0x99D13D6Eu}, {0x8DF4AEB3u, 0x7CC89666u, 0x7062983Fu}, {0x9040CD08u, 0xFBEF2803u, 0xA542131Eu},
        {0x90F2EA83u, 0xCA29B99Bu, 0x7DB0DDCFu}, {0x925F9556u, 0xA53C16CCu, 0x010C40E0u}, {0x92E5AB9Cu, 0xCA9DB7E0u, 0x924E0B2Eu},
        {0x93B7865Du, 0x3E3D2519u, 0xD8134B68u}, {0x959E8330u, 0x51792A5Eu, 0x055E41B8u}, {0x962209E3u, 0x31E53995u, 0x16F556E6u},
        {0x96F5D099u, 0xE100DED0u, 0x986AB111u}, {0x98C80551u, 0x7AB70FDFu, 0x3DFD020Cu}, {0x98E28AFCu, 0xFAFF03DBu, 0x20B78F8Au},
        {0x98FF01DEu, 0x160D1E77u, 0x7729BB15u}, {0x9BEC1DA4u, 0x7371907Du, 0xDA57E552u}, {0x9C650768u, 0x86047C4Cu, 0x14FB0C57u},
        {0x9C7D95DDu, 0xDCD7DEB5u, 0x21922567u}, {0x9C8CAC2Du, 0xEC24375Au, 0xFF6467A5u}, {0x9E78FC0Eu, 0xD6A268D2u, 0xDEA8A3B4u},
        {0x9EBEBE86u, 0xB1F74DE8u, 0x823A919Fu}, {0xA2656CBAu, 0xFF729227u, 0x7C9181BAu}, {0xA39BEBE3u, 0x652C848Au, 0xA51BBC16u},
        {0xA41CF6DCu, 0xB9E75E4Eu, 0x81D65ECCu}, {0xA5BA4702u, 0x5C08ACECu, 0x0AF4407Cu}, {0xA5C60B61u, 0xD10DA869u, 0xB8260944u},
        {0xA5D2F38Bu, 0x5E7F8ADBu, 0xDEF2FA48u}, {0xA701DA5Du, 0x3DB7445Eu, 0x1ACC8D1Au}, {0xA8904442u, 0x97F480C7u, 0x6A4FA34Fu},
        {0xA92C6437u, 0xEB49FBC1u, 0xE2EB2F93u}, {0xAA75EC58u, 0xD520B52Du, 0xAD05810Bu}, {0xAB365384u, 0x2BED2B98u, 0xCCDE7C23u},
        {0xAC5EA0CCu, 0x52C7875Du, 0x34390EB1u}, {0xACE28D93u, 0x0624849Au, 0x77BBB208u}, {0xADABB360u, 0x88A9FA0Fu, 0x88F2EBF7u},
        {0xB735DF15u, 0x81747BF9u, 0x210BDD6Fu}, {0xB740FE63u, 0x604DE9D4u, 0xEACB70FCu}, {0xB8782E5Au, 0x62400676u, 0x4BD91576u},
        {0xBACC4FA8u, 0xB70318A8u, 0x4AB4ABA6u}, {0xBEDC3B6Bu, 0x6E82D5FDu, 0xFA700657u}, {0xBFE31AB7u, 0x2FAC2673u, 0xF3DC6DF1u},
        {0xC0169B58u, 0xD86E7E41u, 0x8430BECFu}, {0xC01C551Fu, 0xC7D0AC1Eu, 0xD143DDB4u}, {0xC092E63Au, 0xCF79A67Au, 0x0F432632u},
        {0xC42A3092u, 0xCF39DCDAu, 0x9EF3EB32u}, {0xC43FFCDFu, 0x64A0A14Du, 0x7A3258E4u}, {0xC5942F67u, 0x6F270372u, 0xF642D450u},
        {0xC5CB8365u, 0x61FB6D0Au, 0x96F9CD58u}, {0xC5DD4D58u, 0xF581EA7Au, 0x30E82C49u}, {0xC7BBE7F0u, 0xA66681FAu, 0xC611B56Eu},
        {0xCA29F11Au, 0xED94AE1Au, 0x94B62061u}, {0xCC59B5C0u, 0x1AC033EBu, 0xE07457EEu}, {0xCC9FB723u, 0x5558C4F6u, 0xE2CC4EF2u},
        {0xCD4897C0u, 0x4D557572u, 0x663091A4u}, {0xCDDFC761u, 0x11E8410Eu, 0xBFFDAF89u}, {0xD0046843u, 0x7C6D73F3u, 0xCDA873E6u},
        {0xD0099CD2u, 0x267FC2F0u, 0xB8AD828Fu}, {0xD14130F3u, 0x440A8DA7u, 0xB5E2098Bu}, {0xD2A1D1B1u, 0x373FE270u, 0x48E9B87Bu},
        {0xD35C5936u, 0xFBEE4986u, 0x7222BE4Bu}, {0xD3F82B86u, 0x096D42FDu, 0x6DC72616u}, {0xD7EBB5DEu, 0xEAE42CFDu, 0xA52CD6CFu},
        {0xD8E0ACD1u, 0xE1F8BC98u, 0x92A769C2u}, {0xDB2CB741u, 0x94FB0E5Eu, 0xAF296673u}, {0xDB72A72Au, 0xA6BAF3A7u, 0x779F93E0u},
        {0xDF5BFCF6u, 0xEE74CA31u, 0xDBEC517Cu}, {0xDFE2E64Cu, 0xC5F7313Du, 0x82365B56u}, {0xE3E8C423u, 0x9B3FE112u, 0x71AF63BDu},
        {0xE47973F1u, 0x134D756Du, 0xC5E82FABu}, {0xE6D15DA8u, 0xA747A23Du, 0x25B8B27Cu}, {0xE870D390u, 0x9B25C0B4u, 0x110FBFF8u},
        {0xE99FC2EEu, 0xBB27D7B3u, 0xEEFEAF65u}, {0xECDF2B0Au, 0x44C6AFC6u, 0x52B8A256u}, {0xEE6F0183u, 0xA397F86Au, 0xA0B450B9u},
        {0xEFC53957u, 0x77215D36u, 0x41A9FB2Eu}, {0xEFC93D81u, 0xF2E8C3E4u, 0x125ED73Fu}, {0xF021317Fu, 0x90FC3C24u, 0xF921B24Au},
        {0xF1F37873u, 0xD6B4747Eu, 0xED5EF849u}, {0xF5D06619u, 0xFA5D3729u, 0x82C3B5E5u}, {0xF6809D43u, 0x19AB0715u, 0xC2A8AB13u},
        {0xF6809D43u, 0xAE7F4F75u, 0xB7E6ACC2u}, {0xFE94A62Au, 0xA29C37C4u, 0x09F77BC4u}, {0xFEB083AEu, 0x320F91AEu, 0x6613195Du},
        {0xFF64EB05u, 0x2A58C5E7u, 0xB93AF8DBu},
    };
    for (size_t i = 0; i < sizeof triples / sizeof *triples; ++i) {
        const char* model = EffectiveText(set, overrides, triples[i][0]);
        const char* upper = EffectiveText(set, overrides, triples[i][1]);
        const char* cased = EffectiveText(set, overrides, triples[i][2]);
        CHECK(model && *model && upper && *upper && cased && *cased, "permit and cased fields exist");
        if (!model || !upper || !cased) continue;
        char title[192], prefixed_cased[192];
        int n = snprintf(title, sizeof title, "%s %s", model, upper);
        CHECK(n > 0 && (size_t)n < sizeof title, "complete permit header");
        CHECK(!HasDoubledWord(0, title) && !HasFactionLeak(title), title);
        int m = snprintf(prefixed_cased, sizeof prefixed_cased, "%s %s", model, cased);
        CHECK(m > 0 && (size_t)m < sizeof prefixed_cased, "complete #PREFIX #NAME cased header");
        CHECK(!HasDoubledWord(0, prefixed_cased) && !HasFactionLeak(prefixed_cased), prefixed_cased);
    }
}

static void AuditEffectiveSet(const char* label, SwRawTextSet* set, SwLocMode mode, const char* artillery) {
    CHECK(set->count == 14u, "all 14 US English TEXT tables");
    CHECK(SwLocDetectModeFromViews(set->views, set->count) == mode, "archive mode");
    SwLocTable table = {0};
    SwLocLoadReport report = {0};
    report.mode = mode;
    int rc = SwLocApplyCuratedOverrides(mode, set->views, set->count, 1, &table,
                                       &report.curated_applied, &report.preserved_forge_credits);
    CHECK(!rc, "merge real archive with the same skip-equal rules as the live pack");
    if (rc) return;
    SwLocGuardNarration(NULL, 0, &table, &report);
    const char* probe = EffectiveText(set, &table, SW_LOC_MODE_PROBE_ID);
    CHECK(probe && !strcmp(probe, artillery), "artillery shell title localized");
    uint32_t total = 0, leaks = 0, doubled = 0, tokens = 0, timed = 0, segments = 0, repairs = 0;
    uint32_t droids = 0, shadow_guards = 0, substitutions = 0, retimed = 0;
    for (uint32_t t = 0; t < set->count; ++t) {
        const SwRawTextView* view = set->views+t;
        for (uint32_t i = 0; i < view->count; ++i) {
            uint32_t id = view->keys[i];
            const char* raw = (const char*)(view->blob + view->offsets[i]);
            const char* override = SwLocLookup(&table, id);
            const char* value = override ? override : raw;
            ++total;
            CHECK(!HasFormatArgument(raw) && !HasFormatArgument(value), "no format arguments");
            CHECK(!HasPackLeak(raw), "pack retains its base faction replacements");
            if (id == SW_LOC_WARBOND_LOCKED_ID || SwLocContainsCI(raw, "forge credit"))
                CHECK(!override, "protected text uses the original provider");
            int leak = HasFactionLeak(value), repeat = HasDoubledWord(id, value);
            int changed = !SamePlaceholders(ExpectedPlaceholders(mode, id, raw), value);
            leaks += leak;
            doubled += repeat;
            tokens += changed;
            const char* token = value;
            size_t length;
            while ((token = NextPlaceholder(token, &length)) != NULL) {
                ++substitutions;
                token += length;
            }
            if (leak || repeat || changed)
                fprintf(stderr, "%s 0x%08X leak=%d doubled=%d placeholders=%d\n", label, id, leak, repeat, changed);
            if (view->name_hash == 0x1C978E745545D8AEULL || strstr(value, "->")) {
                int count = CaptionSegments(value);
                CHECK(count > 0, "every timed caption has visible, ordered, non-overlapping segments");
                static const char* const stock_address[] = {"diver"};
                CHECK(!ContainsTerm(value, stock_address, 1, 1), "captions address the squad as troopers");
                ++timed;
                if (count > 0) segments += (uint32_t)count;
                if (CaptionSegments(raw) < 0) ++repairs;
                else {
                    int different = !SameCaptionTimes(raw, value);
                    retimed += different;
                    CHECK(different == (mode == SW_LOC_MODE_EMPIRE && ImperialVoiceTake(id)),
                          "preserve every valid cue except the separately pinned voice takes");
                }
            }
            if (!_stricmp(value, "KX-Series Security Droid")) ++droids;
            if (!_stricmp(value, "Imperial Shadow Guard")) ++shadow_guards;
        }
    }
    CHECK(total == 20306u, "complete US English key set");
    CHECK(!leaks && !doubled && !tokens, "effective strings retain tokens without leaks or adjacent repeats");
    CHECK(timed == 7300u && segments == 9455u && repairs == 14u, "complete dialogue including repaired source cues");
    CHECK(retimed == (mode == SW_LOC_MODE_EMPIRE ? 5u : 0u), "only the five Imperial voice takes use alternate timing");
    CHECK(substitutions == 1126u, "all native placeholder occurrences retained");
    if (mode == SW_LOC_MODE_EMPIRE)
        CHECK(droids == 2u && shadow_guards == 2u, "one upper/cased KX-Series Security Droid pair on B-27 and one Imperial Shadow Guard pair on RE-824");
    AuditPermitHeaders(set, &table);
    printf("PASS %s tables=%u strings=%u timed=%u segments=%u repaired=%u placeholders=%u leaks=%u doubled=%u placeholder_mismatches=%u\n",
           label, set->count, total, timed, segments, repairs, substitutions, leaks, doubled, tokens);
    SwLocFreeTable(&table);
}

static void AuditRealPackArchive(const char* label, const char* path, SwLocMode mode, const char* artillery) {
    if (!path || !*path) return;
    SwRawTextSet set = {0};
    int rc = SwLocReadAllUsTextsFromPatch(path, &set);
    CHECK(rc == 1, "explicit archive must be readable");
    if (rc != 1) return;
    AuditEffectiveSet(label, &set, mode, artillery);
    const char* picker = getenv("SW_LOC_EMPIRE_PICKER_TEXT");
    if (mode == SW_LOC_MODE_EMPIRE && picker && *picker) {
        /* patch_1063 replaces the entire primary table, not 14 more tables. */
        SwRawTextSet layer = {0};
        rc = SwLocReadAllUsTextsFromPatch(picker, &layer);
        int valid = rc == 1 && layer.count == 1 && layer.views[0].name_hash == SW_LOC_US_TEXT_NAME &&
                    layer.views[0].count == 3246u && SwLocDetectModeFromViews(layer.views, 1) == mode;
        CHECK(valid, "Empire picker is the expected primary TEXT table");
        if (valid) {
            uint32_t t = 0;
            while (t < set.count && set.views[t].name_hash != SW_LOC_US_TEXT_NAME) ++t;
            CHECK(t < set.count, "picker replaces a known table");
            if (t < set.count) {
                SwRawTextView original = set.views[t];
                set.views[t] = layer.views[0];
                AuditEffectiveSet("empire-patch_1042+1063", &set, mode, artillery);
                set.views[t] = original;
            }
        }
        SwLocFreeSet(&layer);
    }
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
        /* A missing companion or invalid descriptor must never suppress
         * the subtitle track. Preserve unrelated dialogue in the merge. */
        SwPatchCandidate movie = {0};
        strcpy(movie.path, path);
        SwLocEntry entries[] = {{SW_LOC_INTRO_ID, "{0.00->1.00}Narration"}, {0xF0000000u, "dialogue"}};
        SwLocTable table = {entries, 2u, NULL, 0u};
        SwLocLoadReport report = {0};
        report.mode = SW_LOC_MODE_EMPIRE;
        report.curated_applied = 2;
        SwLocGuardNarration(&movie, 1, &table, &report);
        CHECK(table.count == 1 && report.curated_applied == 1 && !SwLocLookup(&table, SW_LOC_INTRO_ID) &&
              !strcmp(table.entries[0].text, "dialogue"), "unverified movie falls back to its own captions");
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
    CHECK(SameCaptionTimes("{0.30->0.90}One{1.00->2.00}Two", "{0.30->0.90}A{1.00->2.00}B") &&
          !SameCaptionTimes("{0.30->0.90}One", "{0.31->0.90}One") &&
          !SameCaptionTimes("{0.30->0.90}One", "{0.30->0.90}A{1.00->2.00}B"),
          "cue identity includes starts, ends and segment counts");
    char caption[256];
    CHECK(SwLocPilotLine("{0.00->3.77}LAAT-1 for Clone Troopers.", "{0.00->3.77}", caption, sizeof caption)
          && !strcmp(caption, "{0.00->3.77}LAAT One for Troopers."), "ship-first timing preserved");
    CHECK(SwLocPilotLine("{0.00->3.51}Clone Troopers, LAAT-1!", "{0.00->3.51}", caption, sizeof caption)
          && !strcmp(caption, "{0.00->3.51}Troopers, LAAT One!"), "actor-first timing preserved");
    CHECK(!SwLocPilotLine("Clone Troopers LAAT-1", "{0.00->3.51}", caption, sizeof caption), "non-timed labels preserved");
    CHECK(!SwLocPilotLine("{0.00->3.51}Clone Troopers, LAAT-1!", "{0.00->3.77}", caption, sizeof caption),
          "other timing untouched");
    CHECK(!SwLocPilotLine("{0.00->3.51}Clone Troopers, LAAT-1!", "{0.00->3.51}", caption, 2), "bounded caption");
    CHECK(!SwLocPilotLine("{0.00->3.51}Clone Troopers, LAAT-1 LAAT-1!", "{0.00->3.51}", caption, sizeof caption),
          "ambiguous ship suppressed");
    unsigned both = SW_LOC_ABORTS | SW_LOC_DEPARTURE;
    uint64_t stream = 0x504B55235D21440EULL;
    const char* base_warning = "{0.00->3.34}LAAT-1 preparing to depart. Shuttle launch in 20 seconds.";
    const char* native_warning = "{0.00->3.34}LAAT One preparing to depart. Shuttle launch in 20 seconds.";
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
            const char* ckx = SwLocLookup(&tbl, 0x996FDD44u);
            if (!ckx && picker.blob) ckx = SwLocRawLookup(&picker, 0x996FDD44u);
            const char* cshadow = SwLocLookup(&tbl, 0xECA42A1Fu);
            if (!cshadow && picker.blob) cshadow = SwLocRawLookup(&picker, 0xECA42A1Fu);
            CHECK(c501 && !strcmp(c501, "501st Imperial Clone Trooper (Phase II)"), "501st Phase II Clone renamed");
            CHECK(cscout && !strcmp(cscout, "Imperial Biker Scout"), "Biker Scout renamed");
            CHECK(ckx && !strcmp(ckx, "KX-Series Security Droid"), "B-27 is sole KX-Series Security Droid");
            CHECK(cshadow && !strcmp(cshadow, "Imperial Shadow Guard"), "RE-824 renamed to Imperial Shadow Guard");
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
                CHECK(pilot && strstr(pilot, "Troopers") && strstr(pilot, "LAAT One") && !HasFactionLeak(pilot)
                      && !strstr(pilot, "LAAT-1") && !strstr(pilot, "Clone Troopers"), "native route retains Republic callsigns");
            }
        }
        const char* observed = SwLocLookup(&tbl, 0xC6C583A5u);
        if (!i && getenv("SW_LOC_NATIVE_DEPARTURE") && !strcmp(getenv("SW_LOC_NATIVE_DEPARTURE"), "1")) {
            CHECK(observed && !strcmp(observed, native_warning), "native route uses the localized timed departure");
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
            SwLocEntry entries[] = {{SW_LOC_INTRO_ID, "{0.00->1.00}Narration"}, {0xF0000000u, "dialogue"}};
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
    TestSparseForgeCreditsPilotCaptions(argv[1]);
    TestForgeCreditsMixedOverlay(argv[1]);
    AuditRealPackArchive("clones-patch_38", getenv("SW_LOC_CLONES_TEXT"),
                         SW_LOC_MODE_CLONES, "Republic Artillery: Explosive");
    AuditRealPackArchive("empire-patch_1042", getenv("SW_LOC_EMPIRE_TEXT"),
                         SW_LOC_MODE_EMPIRE, "Imperial Artillery: Explosive");

    if (g_failed != 0) {
        fprintf(stderr, "FAILED %d / %d checks\n", g_failed, g_checks);
        return 1;
    }
    printf("PASS %d checks\n", g_checks);
    return 0;
}
