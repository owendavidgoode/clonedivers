#ifndef SW_LOC_PILOT_CAPTIONS_H
#define SW_LOC_PILOT_CAPTIONS_H

/* Build 25480438. Require both exact US pilot banks. A replacement stream
 * anywhere in the selected patches blocks only the corresponding group. */
enum { SW_LOC_ABORTS = 1u, SW_LOC_DEPARTURE = 2u };

static unsigned SwLocPilotAvailability(unsigned mask, uint64_t kind, uint64_t key) {
    if (kind != 0x504B55235D21440EULL) return mask;
    if (key == 0x8C954FAFE2E27435ULL) return mask & ~SW_LOC_DEPARTURE;
    if (key == 0xD7F3656FAB013E27ULL || key == 0xD994832667085E8FULL ||
        key == 0x3A56B668257659FCULL) return mask & ~SW_LOC_ABORTS;
    return mask;
}

static unsigned SwLocNativePilotRoutes(const SwPatchCandidate* list, int count) {
    unsigned found = 0, mask = SW_LOC_ABORTS | SW_LOC_DEPARTURE;
    for (int i = 0; i < count; ++i) {
        FILE* fp = fopen(list[i].path, "rb");
        if (!fp) return 0;
        uint8_t head[72], row[80];
        int valid = fread(head, 1, sizeof head, fp) == sizeof head && SwLocReadU32(head) == SW_LOC_ARCHIVE_MAGIC;
        uint32_t nt = valid ? SwLocReadU32(head + 4) : 0, nf = valid ? SwLocReadU32(head + 8) : 0;
        valid = valid && nt <= SW_LOC_MAX_TYPES && nf <= SW_LOC_MAX_FILES && fseek(fp, 32L*nt, SEEK_CUR) == 0;
        for (uint32_t j = 0; valid && j < nf; ++j) {
            if (fread(row, 1, sizeof row, fp) != sizeof row) { valid = 0; break; }
            uint64_t key = SwLocReadU64(row), kind = SwLocReadU64(row + 8);
            mask = SwLocPilotAvailability(mask, kind, key);
            if (kind != 0x535A7BD3E650D799ULL) continue;
            unsigned bit = key == 0xD367351049E23B33ULL ? 1u : key == 0x25A020F2C2A31A89ULL ? 2u : 0u;
            if (!bit) continue;
            const char* hash = bit == 1u ?
                "377dcc1983a24c671ee329d9846085fe03df2a960052e6d9dbc0e2c837346211" :
                "1dd84b0bdb314387d2150738f66c6d6442fdbe3c64ffb2514dc9870591a2bba6";
            valid = !(found & bit) && SwLocReadU32(row + 56) == 4138u &&
                    SwLocKnownExtent(list[i].path, SwLocReadU64(row + 16), 4138u, hash);
            found |= bit;
        }
        fclose(fp);
        if (!valid) return 0;
    }
    return found == 3u ? mask : 0u;
}

/* The native pilot take uses a short call sign. Keep Republic names and
 * preserve timestamps, punctuation and surrounding subtitle text exactly. */
static int SwLocPilotLine(const char* text, const char* timing, char* dest, size_t capacity) {
    if (!text || strncmp(text, timing, strlen(timing)) != 0) return 0;
    const char* actors = strstr(text, "Clone Troopers");
    const char* ship = strstr(text, "LAAT-1");
    if (!actors || !ship || strstr(actors+1, "Clone Troopers") || strstr(ship+1, "LAAT-1")) return 0;
    size_t n = strlen(text);
    if (n >= capacity || n < 20) return 0;
    size_t written = 0;
    for (const char* p = text; *p;) {
        if (p == actors) {
            memcpy(dest+written, "Troopers", 8);
            written += 8;
            p += 14;
        } else if (p == ship) {
            memcpy(dest+written, "LAAT One", 8);
            written += 8;
            p += 6;
        } else {
            dest[written++] = *p++;
        }
    }
    dest[written] = 0;
    return 1;
}

static const char* SwLocPilotWarning(unsigned mask, const char* source) {
    if (!(mask & SW_LOC_DEPARTURE) || !source ||
        strcmp(source, "{0.00->3.34}LAAT-1 preparing to depart. Shuttle launch in 20 seconds.")) return NULL;
    return "{0.00->3.34}LAAT One preparing to depart. Shuttle launch in 20 seconds.";
}

static int SwLocApplyPilotCaptions(const SwPatchCandidate* list, int count,
    const SwRawTextView* pack, uint32_t packs, const SwRawTextView* base, uint32_t bases,
    SwLocTable* table, SwLocLoadReport* report) {
    if (report->mode != SW_LOC_MODE_CLONES) return 0;
    unsigned mask = SwLocNativePilotRoutes(list, count);
    if (!mask) return 0;
    char lines[3][256];
    SwCuratedOverride captions[4] = {
        {0x3163F674u, lines[0]}, {0xA70B2295u, lines[1]}, {0xF4462291u, lines[2]}
    };
    const char* timings[] = {"{0.00->3.51}", "{0.00->4.57}", "{0.00->3.77}"};
    uint32_t used = (mask & SW_LOC_ABORTS) ? 3u : 0u;
    for (unsigned j = 0; j < used; ++j) {
        const char* source = SwLocRawLookupAcrossViews(pack, packs, captions[j].id);
        if (!SwLocPilotLine(source, timings[j], lines[j], sizeof lines[j])) {
            used = 0;
            break;
        }
    }
    const char* warning = SwLocPilotWarning(mask, SwLocRawLookupAcrossViews(pack, packs, 0xC6C583A5u));
    if (warning) {
        /* Keep the override merge sorted with and without the abort group. */
        if (used) captions[3] = captions[2];
        SwCuratedOverride departure = {0xC6C583A5u, warning};
        captions[used ? 2 : 0] = departure;
        ++used;
    }
    if (!used) return 0;
    uint32_t applied = 0;
    int rc = SwLocMergeOverrides(SW_LOC_MODE_CLONES, captions, used, base, bases, 0, table, &applied, &report->preserved_forge_credits);
    if (!rc) report->curated_applied += applied;
    return rc;
}

#endif
