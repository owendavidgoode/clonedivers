/* Standalone host: fake game memory and audio, real Win32 hashing/archive parsing. Never opens a game process. */
#undef NDEBUG
#include <assert.h>
#include <windows.h>
static ULONGLONG clockMs;
#define GetTickCount64() clockMs
#include "../src/empire_lego_yoda.c"
struct HfMod { const HfApi* api; };
static HfApi api;
static struct HfMod mod;
static unsigned char players[0x500], user[0xB400], health[0x1100], manager[0xC00], playerDesc[24], healthDesc[24], kit[64], healthRecord[0x1B8];
static uintptr_t playerCell, userCell, healthCell, emCell, invCell, kitPointer, healthPointer;
static uint32_t mapEntries[8];
static int calls, saluteCalls, playback = 1, checks;
static uint32_t state = HF_STATE_MISSION;
static int badPin, missingMapping, relocated;
static unsigned reads, codeReads;
static uint32_t replacementAvatar;
#define CHECK(x) do { assert(x); checks++; } while (0)
static void Put32(void* p, size_t at, uint32_t value) { memcpy((char*)p + at, &value, 4); }
static void Put64(void* p, size_t at, uint64_t value) { memcpy((char*)p + at, &value, 8); }
static int TestRead(uintptr_t p, void* out, size_t n) { reads++; if (p < 65536) return 1; memcpy(out, (void*)p, n); return 0; }
static uintptr_t Global(HfMod* m, const char* name)
{
    (void)m;
    if (!strcmp(name, "PlayerManager")) return (uintptr_t)&playerCell;
    if (!strcmp(name, "LocalUser")) return (uintptr_t)&userCell;
    if (!strcmp(name, "HealthManager")) return (uintptr_t)&healthCell;
    if (!strcmp(name, "EntityManager")) return emCell ? (uintptr_t)&emCell : 0;
    if (!strcmp(name, "InventoryManager")) return invCell ? (uintptr_t)&invCell : 0;
    return 0;
}
static uint32_t GameState(HfMod* m) { (void)m; return state; }
static uint32_t Entity(HfMod* m, uint32_t network)
{
    (void)m;
    if (missingMapping) return UINT32_MAX;
    if (replacementAvatar) return replacementAvatar;
    if (network == 580) return 710;
    if (network == 606) return 738;
    if (network == 0x7FFF) return UINT32_MAX;
    return network + 10;
}
static void Log(HfMod* m, const char* format, ...) { (void)m; (void)format; }
static void Status(HfMod* m, const char* text) { (void)m; (void)text; }
static uintptr_t Module(const char* name, size_t* size)
{
    (void)size;
    if (name && !strcmp(name, "helldivers2.exe")) return exeBase;
    return game;
}
static int Code(uintptr_t p, void* out, size_t n)
{
    /* HellForge 0.5 entity table: 4,096 records at EntityManager + 0x1000. */
    static const struct { uint32_t rva; unsigned char bytes[7]; } sites[] = {
        {CD_EM_SITE_REC8_RVA, {0x48, 0x8D, 0x80, 0x00, 0x02, 0, 0}}, {CD_EM_SITE_REC1_RVA, {0x49, 0x8D, 0x85, 0x00, 0x10, 0, 0}},
        {CD_EM_SITE_CNT1_RVA, {0x8B, 0xD0, 0xBA, 0x00, 0x10, 0, 0}}, {CD_EM_SITE_CNT2_RVA, {0xF3, 0x00, 0x3D, 0x00, 0x10, 0, 0}}};
    codeReads++;
    for (size_t i = 0; relocated && i < 4; i++)
        if (p == game + sites[i].rva && n == 7) { memcpy(out, sites[i].bytes, 7); return 0; }
    for (size_t i = 0; i < sizeof kPassivePins / sizeof kPassivePins[0]; i++)
        if (p == game + kPassivePins[i].rva && n == kPassivePins[i].size)
        { memcpy(out, kPassivePins[i].bytes, n); if (badPin && !i) ((unsigned char*)out)[0] ^= 1; return 0; }
    return 1;
}
static BOOL WINAPI Play(LPCWSTR wav, HMODULE module, DWORD flags)
{
    (void)module;
    CHECK((flags & SND_MEMORY) && (flags & SND_ASYNC));
    if (saluteAudio && wav == (LPCWSTR)saluteAudio) { CHECK(flags & SND_NOSTOP); saluteCalls++; return playback; }
    CHECK(wav == (LPCWSTR)audio);
    calls++;
    return playback;
}
static void Observe(void) { Tick((HfMod*)&mod, 0.016f, NULL); }
static void MarkDead(void) { Put32(players, 0x2E0, 2); Put32(healthRecord, 0x19C, 2); }
static void Die(void)
{
    MarkDead();
    HfPlayerEvent event = {{sizeof event, HF_ON_PLAYER_DOWN, 1}, 42, 100, 1};
    Down((HfMod*)&mod, &event, NULL);
}
static size_t resetVisual;
static void Reset(void)
{
    memset(&saved, 0, sizeof saved);
    memset(consumedRing, 0, sizeof consumedRing); consumedRingCursor = 0; reportedPollRejection = 0;
    memset(greetings, 0, sizeof greetings); healUntil = 0;
    clockMs = 1000; lastSample = 0; missingMapping = 0; replacementAvatar = 0;
    memset(players, 0, sizeof players); memset(user, 0, sizeof user); memset(manager, 0, sizeof manager);
    memset(health, 0, sizeof health); memset(kit, 0, sizeof kit); memset(healthRecord, 0, sizeof healthRecord);
    playerCell = (uintptr_t)players; userCell = (uintptr_t)user; healthCell = (uintptr_t)health;
    Put32(players, 0x84, 1); Put64(players, 0x2C8, 42); Put64(user, 0xB398, 42);
    Put64(players, 0xE8, (uintptr_t)playerDesc); Put32(playerDesc, 8, 100);
    Put32(players, 0x2E0, 3); Put32(players, 0x3A8, 200);
    Put64((void*)game, 0x33264F8, (uintptr_t)manager);
    Put32(manager, 0x8E8, 1); Put64(manager, 0x930, (uintptr_t)mapEntries);
    Put32(manager, 0x938, 4); Put32(manager, 0x93C, UINT32_MAX); Put32(manager, 0x940, 1);
    for (int i = 0; i < 8; i++) mapEntries[i] = UINT32_MAX;
    mapEntries[0] = 100; mapEntries[1] = 0;
    Put64(manager, 0x948, (uintptr_t)playerDesc); Put32(manager, 0x96C + 12, visuals[resetVisual].kit);
    kitPointer = (uintptr_t)kit; Put64(manager, 0, (uintptr_t)&kitPointer); Put32(manager, 8, 1); Put32(kit, 0, visuals[resetVisual].kit);
    Put32(health, 0x1020, 1); healthPointer = (uintptr_t)healthDesc;
    Put64(health, 0x1048, (uintptr_t)&healthPointer); Put64(health, 0x1058, (uintptr_t)healthRecord); Put32(healthDesc, 8, 210);
    ready = proven = gameLoaded = 1; calls = 0; saluteCalls = 0; playback = 1; state = HF_STATE_MISSION; play = Play;
}

/* Write a valid minimal 16-bit PCM RIFF/WAVE file for offline Salute tests */
static void WriteMinimalWave(const wchar_t* path, int corrupt)
{
    unsigned char wav[64] = {0};
    memcpy(wav + 0, "RIFF", 4);
    Put32(wav, 4, corrupt == 2 ? 57u : 56u); /* 2: RIFF size runs past the file */
    memcpy(wav + 8, corrupt == 1 ? "XXXX" : "WAVE", 4);
    memcpy(wav + 12, "fmt ", 4);
    Put32(wav, 16, 16u);
    uint16_t pcmTag = 1u, ch = 1u, blockAlign = 2u, bits = 16u;
    memcpy(wav + 20, &pcmTag, 2);
    memcpy(wav + 22, &ch, 2);
    Put32(wav, 24, 48000u);
    Put32(wav, 28, 96000u);
    memcpy(wav + 32, &blockAlign, 2);
    memcpy(wav + 34, &bits, 2);
    memcpy(wav + 36, "data", 4);
    Put32(wav, 40, 20u);
    HANDLE out = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    CHECK(out != INVALID_HANDLE_VALUE);
    DWORD wrote = 0;
    CHECK(WriteFile(out, wav, sizeof wav, &wrote, NULL) && wrote == sizeof wav);
    CloseHandle(out);
}

static void SetBindPose(float mats[SALUTE_AVATAR_NODES][16])
{
    memset(mats, 0, sizeof(float) * SALUTE_AVATAR_NODES * 16u);
    for (unsigned i = 0; i < SALUTE_AVATAR_NODES; i++)
    {
        mats[i][0] = mats[i][5] = mats[i][10] = mats[i][15] = 1.0f;
    }
    /* Verified Helldiver avatar bind-pose coordinates */
    mats[AV_NODE_ROOT][12] = 0.0f;        mats[AV_NODE_ROOT][13] = 0.0f;       mats[AV_NODE_ROOT][14] = 0.0f;
    mats[AV_NODE_HIPS][12] = 0.0f;        mats[AV_NODE_HIPS][13] = -0.02f;     mats[AV_NODE_HIPS][14] = 0.98f;
    mats[AV_NODE_CHEST][12] = 0.0f;       mats[AV_NODE_CHEST][13] = -0.029f;   mats[AV_NODE_CHEST][14] = 1.344f;
    mats[AV_NODE_L_SHOULDER][12] = -0.21f; mats[AV_NODE_L_SHOULDER][13] = -0.069f; mats[AV_NODE_L_SHOULDER][14] = 1.474f;
    mats[AV_NODE_L_HAND][12] = -0.30f;    mats[AV_NODE_L_HAND][13] = 0.02f;    mats[AV_NODE_L_HAND][14] = 0.92f;
    mats[AV_NODE_R_SHOULDER][12] = +0.21f; mats[AV_NODE_R_SHOULDER][13] = -0.069f; mats[AV_NODE_R_SHOULDER][14] = 1.474f;
    mats[AV_NODE_R_ELBOW][12] = +0.34f;   mats[AV_NODE_R_ELBOW][13] = -0.04f;  mats[AV_NODE_R_ELBOW][14] = 1.22f;
    mats[AV_NODE_R_HAND][12] = +0.32f;    mats[AV_NODE_R_HAND][13] = 0.12f;    mats[AV_NODE_R_HAND][14] = 0.94f;
    mats[AV_NODE_HEAD][12] = 0.0f;        mats[AV_NODE_HEAD][13] = -0.025f;    mats[AV_NODE_HEAD][14] = 1.691f;
}

static void SetSuperEarthSalutePose(float mats[SALUTE_AVATAR_NODES][16])
{
    SetBindPose(mats);
    /* Super Earth Salute: right upper arm horizontal (+X), right forearm vertical (+Z), fist at head height */
    mats[AV_NODE_R_ELBOW][12] = +0.49f; mats[AV_NODE_R_ELBOW][13] = -0.05f; mats[AV_NODE_R_ELBOW][14] = 1.47f;
    mats[AV_NODE_R_HAND][12]  = +0.48f; mats[AV_NODE_R_HAND][13]  = -0.02f; mats[AV_NODE_R_HAND][14]  = 1.75f;
}

static void SetCasualTempleSalutePose(float mats[SALUTE_AVATAR_NODES][16])
{
    SetBindPose(mats);
    /* Casual Salute: right elbow flared out, right hand at right temple */
    mats[AV_NODE_R_ELBOW][12] = +0.44f; mats[AV_NODE_R_ELBOW][13] = +0.04f; mats[AV_NODE_R_ELBOW][14] = 1.50f;
    mats[AV_NODE_R_HAND][12]  = +0.16f; mats[AV_NODE_R_HAND][13]  = +0.05f; mats[AV_NODE_R_HAND][14]  = 1.71f;
}

/* The controls recorded player 5, avatar 710 at lifecycle 3 then 2, and 738 at 3.
 * There was no logged Down invocation. Native health >= 2 is a fixture input, not in the receipt. */
static void RecordedMissingDown(void)
{
    Reset(); sampleEvery = 100;
    Put32(playerDesc, 8, 5); mapEntries[2] = 5; mapEntries[3] = 0;
    Put32(players, 0x3A8, 580); Put32(healthDesc, 8, 710);
    Observe(); CHECK(saved.avatar == 710 && saved.network == 580 && saved.player == 5 && calls == 0);
    MarkDead();
    clockMs += 100; Observe(); CHECK(calls == 1);
    clockMs += 100; Observe(); CHECK(calls == 1);
    HfPlayerEvent late = {{sizeof late, HF_ON_PLAYER_DOWN, 1}, 42, 5, 1};
    Down((HfMod*)&mod, &late, NULL); CHECK(calls == 1);
    Put32(players, 0x2E0, 3); Put32(players, 0x3A8, 606);
    Put32(healthDesc, 8, 738); Put32(healthRecord, 0x19C, 0);
    clockMs += 5000; Observe(); CHECK(saved.avatar == 738 && calls == 1);
    Down((HfMod*)&mod, &late, NULL); CHECK(calls == 1);
    sampleEvery = 0;
}

static int pinNumber, refusePin;
static int SaluteMatch(uintptr_t address, const char* pattern)
{
    return address && *pattern && ++pinNumber != refusePin;
}

static void RunSaluteTests(const wchar_t* fixtureDir)
{
    api.code_matches = SaluteMatch;
    for (refusePin = 0; refusePin <= 7; ++refusePin)
    {
        pinNumber = 0;
        CHECK(SaluteCode(1, 2) == !refusePin);
    }
    /* 1. Optional WAV loader: absent -> graceful silent fallback; corrupt -> rejected; valid -> loaded */
    CHECK(!LoadOptionalSaluteWave(fixtureDir) && !saluteReady && saluteAudio == NULL);
    wchar_t audioDir[1100], salutePath[1100];
    swprintf(audioDir, 1100, L"%ls\\audio", fixtureDir);
    CHECK(CreateDirectoryW(audioDir, NULL) || GetLastError() == ERROR_ALREADY_EXISTS);
    swprintf(salutePath, 1100, L"%ls\\stormtrooper-salute.wav", audioDir);
    for (int corrupt = 1; corrupt <= 2; ++corrupt)
    {
        WriteMinimalWave(salutePath, corrupt);
        CHECK(!LoadOptionalSaluteWave(fixtureDir) && !saluteReady);
    }
    WriteMinimalWave(salutePath, 0);
    CHECK(LoadOptionalSaluteWave(fixtureDir) && saluteReady && saluteAudio != NULL && saluteAudioSize == 64u);

    /* 2. Build synthetic EntityManager + UnitManager + InventoryManager in heap memory */
    unsigned char* fakeExe = (unsigned char*)calloc(1, 0x1A20000);
    unsigned char* fakeEm = (unsigned char*)calloc(1, 0xF40000);
    unsigned char* fakeUm = (unsigned char*)calloc(1, 0x200);
    unsigned char* fakeInv = (unsigned char*)calloc(1, 0x200);
    uint32_t* emBuckets = (uint32_t*)calloc(16, sizeof(uint32_t));
    uint32_t* invBuckets = (uint32_t*)calloc(16, sizeof(uint32_t));
    unsigned char* invRecords = (unsigned char*)calloc(4, 0x30);
    uintptr_t* umSlots = (uintptr_t*)calloc(8, sizeof(uintptr_t));
    uint8_t* umGens = (uint8_t*)calloc(8, 1);
    unsigned char* fakeUnit = (unsigned char*)calloc(1, 0x200);
    float (*worldPoses)[16] = (float (*)[16])calloc(SALUTE_AVATAR_NODES, sizeof(float[16]));
    CHECK(fakeExe && fakeEm && fakeUm && fakeInv && emBuckets && invBuckets && invRecords && umSlots && umGens && fakeUnit && worldPoses);

    exeBase = (uintptr_t)fakeExe;
    emCell = (uintptr_t)fakeEm;
    invCell = (uintptr_t)fakeInv;

    /* Wire EntityManager map at +0xF1AEB0: avatar=210 -> descIdx=3 -> unitHandle=(gen=5<<22)|2 */
    for (int i = 0; i < 16; i++) emBuckets[i] = UINT32_MAX;
    uint32_t avatarId = 210u, descIdx = 3u, unitIdx = 2u;
    uint8_t unitGen = 5u;
    uint32_t unitHandle = ((uint32_t)unitGen << 22) | unitIdx;
    emBuckets[(avatarId & 7u) * 2u] = avatarId;
    emBuckets[(avatarId & 7u) * 2u + 1u] = descIdx;
    Put64(fakeEm, SALUTE_EM_ENTITY_MAP + 0, (uintptr_t)emBuckets);
    Put32(fakeEm, SALUTE_EM_ENTITY_MAP + 8, 8u);
    Put32(fakeEm, SALUTE_EM_ENTITY_MAP + 12, UINT32_MAX);
    Put32(fakeEm, SALUTE_EM_ENTITY_MAP + 16, 1u);

    uintptr_t descAt = (uintptr_t)fakeEm + (uintptr_t)CD_EM_DEFAULT_OFFSET + (uintptr_t)descIdx * 24u;
    Put64((void*)descAt, 0, SALUTE_AVATAR_RESOURCE);
    Put32((void*)descAt, 8, avatarId);
    Put32((void*)descAt, 12, unitHandle);
    Put32((void*)descAt, 16, 200u);
    Put32((void*)descAt, 20, 1u);

    /* Wire UnitManager at exe + 0x1A100F0 */
    Put64(fakeExe, SALUTE_EXE_UNITS_RVA, (uintptr_t)fakeUm);
    Put64(fakeUm, 0x88, (uintptr_t)umSlots);
    Put32(fakeUm, 0x98, 8u);
    Put64(fakeUm, 0xA0, (uintptr_t)umGens);
    umGens[unitIdx] = unitGen;
    umSlots[unitIdx] = (uintptr_t)fakeUnit;
    Put64(fakeUnit, 0x00, exeBase + SALUTE_EXE_UNIT_VTABLE_RVA);
    Put32(fakeUnit, 0x70, SALUTE_AVATAR_NODES);
    Put64(fakeUnit, 0x88, (uintptr_t)worldPoses);

    /* Wire InventoryManager at invCell: avatar=210 -> recIdx=1 */
    for (int i = 0; i < 16; i++) invBuckets[i] = UINT32_MAX;
    invBuckets[(avatarId & 7u) * 2u] = avatarId;
    invBuckets[(avatarId & 7u) * 2u + 1u] = 1u;
    Put64(fakeInv, 0x28 + 0, (uintptr_t)invBuckets);
    Put32(fakeInv, 0x28 + 8, 8u);
    Put32(fakeInv, 0x28 + 12, UINT32_MAX);
    Put32(fakeInv, 0x28 + 16, 1u);
    Put64(fakeInv, 0x50, (uintptr_t)invRecords);

    unsigned char partnerDesc[24] = {0}, otherHealth[24] = {0}, secondUnit[0x200];
    unsigned char records[4][0x1B8] = {0}, extraHealth[2][24] = {0}, extraDesc[2][24] = {0};
    uintptr_t descriptors[4] = {(uintptr_t)healthDesc, (uintptr_t)otherHealth};
    float partner[SALUTE_AVATAR_NODES][16];
    Put32(partnerDesc, 8, 101);
    Put32(otherHealth, 8, 211);
    memcpy(secondUnit, fakeUnit, sizeof secondUnit);
    Put64(secondUnit, 0x88, (uintptr_t)partner);
    umSlots[3] = (uintptr_t)secondUnit;
    umGens[3] = unitGen;
    emBuckets[6] = 211; emBuckets[7] = 4;
    invBuckets[6] = 211; invBuckets[7] = 2;
    memcpy((void*)(descAt + 24), (void*)descAt, 24);
    Put32((void*)descAt, 32, 211);
    Put32((void*)descAt, 36, unitHandle + 1);
    Put32((void*)descAt, 40, 201);
    Reset(); ready = 0; sampleEvery = 100; codeReads = 0;
    SetSuperEarthSalutePose(worldPoses);
    for (int t = 0; t < 10; ++t) { clockMs += 100; Observe(); }
    CHECK(!saluteCalls); /* solo */
    Put32(players, 0x84, 2);
    Put64(players, 0x300, 43); Put32(players, 0x318, 3); Put32(players, 0x3C8, 201);
    Put64(players, 0xF0, (uintptr_t)partnerDesc);
    Put32(health, 0x1020, 2); Put64(health, 0x1048, (uintptr_t)descriptors);
    Put64(health, 0x1058, (uintptr_t)records);
    Put32(manager, 0x8E8, 2); Put64(manager, 0x950, (uintptr_t)partnerDesc);
    mapEntries[2] = 101; mapEntries[3] = 1;
    const uint32_t armor = visuals[resetVisual].kit;
    Put32(manager, 0x9B0 + 12, armor);
    SetCasualTempleSalutePose(partner);
    for (unsigned i = 0; i < SALUTE_AVATAR_NODES; i++) {
        partner[i][12] *= -1;
        partner[i][13] = 2 - partner[i][13];
    }
    for (int t = 0; t < 8; ++t) { clockMs += 100; Observe(); }
    CHECK(saluteCalls == (empireReady ? 1 : 0));
    CHECK(!calls);
    if (empireReady)
    {
        /* A refused cue backs off for 1 s instead of spamming every 100 ms, then retries while held. */
        memset(greetings, 0, sizeof greetings);
        playback = 0;
        for (int t = 0; t < 15; ++t) { clockMs += 100; Observe(); }
        CHECK(saluteCalls == 3);
        for (unsigned k = 0; k < 8; ++k) CHECK(!greetings[k].consumed && !greetings[k].fired);
        playback = 1;
        for (int t = 0; t < 9; ++t) { clockMs += 100; Observe(); }
        CHECK(saluteCalls == 3);
        clockMs += 100; Observe();
        CHECK(saluteCalls == 4);
        Greeting* pair = NULL;
        for (unsigned k = 0; k < 8; ++k) if (greetings[k].consumed) pair = &greetings[k];
        CHECK(pair && pair->fired == clockMs);
        SetBindPose(worldPoses);
        clockMs += 100; Observe();
        CHECK(!pair->consumed);
        SetSuperEarthSalutePose(worldPoses);
        for (int t = 0; t < 78; ++t) { clockMs += 100; Observe(); }
        CHECK(saluteCalls == 4 && !pair->consumed);
        clockMs += 100; Observe();
        CHECK(saluteCalls == 5 && pair->consumed && pair->fired == clockMs);
        pair->last[0].root[0] += 0.1f;
        clockMs += 100; Observe();
        CHECK(!pair->consumed && !pair->arm[0].held);

        /* Lowering one arm leaves a valid staggered reply for three seconds.
         * A busy audio device must still be retried at most once per second. */
        memset(greetings, 0, sizeof greetings);
        playback = 0;
        for (int t = 0; t < 5; ++t) { clockMs += 100; Observe(); }
        CHECK(saluteCalls == 6);
        SetBindPose(worldPoses);
        for (int t = 0; t < 9; ++t) { clockMs += 100; Observe(); }
        CHECK(saluteCalls == 6);
        playback = 1;
        clockMs += 100; Observe();
        CHECK(saluteCalls == 7);
        SetSuperEarthSalutePose(worldPoses);

        /* Each client hears its own exchanges. Three peers facing the same
         * local player must consume three pairs with only one audio attempt. */
        for (unsigned i = 2; i < 4; ++i)
        {
            Put32(extraDesc[i-2], 8, 100+i);
            Put32(extraHealth[i-2], 8, 210+i);
            descriptors[i] = (uintptr_t)extraHealth[i-2];
            Put64(players, 0x2C8+i*0x38, 42+i);
            Put32(players, 0x2E0+i*0x38, 3);
            Put32(players, 0x3A8+i*0x20, 200+i);
            Put64(players, 0xE8+i*8, (uintptr_t)extraDesc[i-2]);
            Put64(manager, 0x948+i*8, (uintptr_t)extraDesc[i-2]);
            Put32(manager, 0x96C+i*0x44+12, armor);
            mapEntries[i*2] = 100+i; mapEntries[i*2+1] = i;
            emBuckets[4+i*2] = invBuckets[4+i*2] = 210+i;
            emBuckets[5+i*2] = 3+i; invBuckets[5+i*2] = i;
            uintptr_t row = descAt + 24*i;
            memcpy((void*)row, (void*)descAt, 24);
            Put32((void*)row, 8, 210+i); Put32((void*)row, 12, unitHandle+i);
            Put32((void*)row, 16, 200+i);
            umSlots[2+i] = (uintptr_t)secondUnit; umGens[2+i] = unitGen;
            Put32(players, 0x84, i+1); Put32(health, 0x1020, i+1); Put32(manager, 0x8E8, i+1);
            memset(greetings, 0, sizeof greetings);
            saluteCalls = 0;
            for (int t = 0; t < 10; ++t) { clockMs += 100; Observe(); }
            unsigned consumed = 0;
            for (unsigned k = 0; k < 8; ++k) consumed += greetings[k].consumed;
            CHECK(consumed == i);
            CHECK(saluteCalls == 1);
        }
        Put32(players, 0x84, 2); Put32(health, 0x1020, 2); Put32(manager, 0x8E8, 2);
        /* Interrupt a real pending reply for one sample, then reuse the
         * same IDs and outfit. A reply must not complete the old exchange. */
        for (int gap = 0; gap < 5; ++gap)
        {
            memset(greetings, 0, sizeof greetings);
            SetBindPose(worldPoses);
            for (int t = 0; t < 6; ++t) { clockMs += 100; Observe(); }
            partner[AV_NODE_R_HAND][14] = 0.92f;
            if (gap == 0) Put32(players, 0x84, 1);
            if (gap == 1) Put32(records[1], 0x19C, 2);
            if (gap == 2) Put64((void*)descAt, 24, 123);
            if (gap == 3) Put32(manager, 0x9B0 + 12, 123);
            if (gap == 4)
            {
                HfStateEvent leave = {.from=HF_STATE_MISSION, .to=HF_STATE_SHIP};
                State(&mod, &leave, NULL);
            }
            clockMs += 100; Observe();
            Put32(players, 0x84, 2); Put32(records[1], 0x19C, 0);
            Put64((void*)descAt, 24, SALUTE_AVATAR_RESOURCE);
            Put32(manager, 0x9B0 + 12, armor);
            SetSuperEarthSalutePose(worldPoses);
            for (int t = 0; t < 7; ++t) { clockMs += 100; Observe(); }
            CHECK(saluteCalls == 1);
            partner[AV_NODE_R_HAND][14] = 1.71f;
        }
        enum { SINGLE, STIM, AIM, RELOAD, HUG, THROW, SPRINT, FAST_HAND, AWAY, TOO_FAR,
               DEAD, DOWN, UNKNOWN, WRONG_LOCAL, ALIAS, BAD_UNIT, HEAL, WRONG_STATE, LATE, CASES };
        for (int test = 0; test < CASES; ++test)
        {
            memset(greetings, 0, sizeof greetings);
            state = HF_STATE_MISSION;
            SetSuperEarthSalutePose(worldPoses);
            switch (test) {
            case SINGLE: case LATE: SetBindPose(worldPoses); break;
            case STIM: SetCasualTempleSalutePose(worldPoses); worldPoses[AV_NODE_R_HAND][14] = 1.59f; break;
            case AIM: worldPoses[AV_NODE_R_HAND][13] = 0.55f; break;
            case RELOAD: worldPoses[AV_NODE_L_HAND][14] = 1.35f; break;
            case HUG: worldPoses[AV_NODE_L_HAND][14] = 1.60f; break;
            case THROW: Put32(invRecords, 0x7C, 4); break;
            case AWAY: worldPoses[AV_NODE_ROOT][13] = 4; break;
            case TOO_FAR: worldPoses[AV_NODE_ROOT][13] = -6.51f; break;
            case DEAD: Put32(records[1], 0x19C, 2); break;
            case DOWN: Put32(players, 0x2E0, 2); break;
            case UNKNOWN: Put32(manager, 0x9B0 + 12, 123); break;
            case WRONG_LOCAL: Put32(manager, 0x96C + 12, 123); break;
            case ALIAS: Put32(players, 0x3C8, 200); break;
            case BAD_UNIT: umGens[3]++; break;
            case HEAL: Healed(&mod, NULL, NULL); break;
            case WRONG_STATE: state = 0; break;
            }
            for (int t = 0; t < 10; ++t) {
                if (test == SPRINT) worldPoses[AV_NODE_ROOT][12] += 0.10f;
                if (test == FAST_HAND) worldPoses[AV_NODE_R_HAND][12] = t % 2 ? .43f : .48f;
                clockMs += 100; Observe();
            }
            if (test == LATE) {
                partner[AV_NODE_R_HAND][14] = 0.92f;
                for (int t = 0; t < 32; ++t) { clockMs += 100; Observe(); }
                SetSuperEarthSalutePose(worldPoses);
                for (int t = 0; t < 8; ++t) { clockMs += 100; Observe(); }
                partner[AV_NODE_R_HAND][14] = 1.71f;
            }
            CHECK(saluteCalls == 1);
            Put32(invRecords, 0x7C, 0); Put32(records[1], 0x19C, 0);
            Put32(players, 0x2E0, 3); Put32(players, 0x3C8, 201);
            Put32(manager, 0x9B0 + 12, armor); Put32(manager, 0x96C + 12, armor);
            umGens[3] = unitGen; healUntil = 0;
        }
        memset(greetings, 0, sizeof greetings);
        state = HF_STATE_SHIP;
        for (int t = 0; t < 190; ++t) {
            if (t == 0 || t == 12 || t == 155) SetCasualTempleSalutePose(worldPoses);
            if (t == 6 || t == 150 || t == 162) SetBindPose(worldPoses);
            if (t == 6 || t == 150) partner[AV_NODE_R_HAND][14] = 0.92f;
            if (t == 12 || t == 170) partner[AV_NODE_R_HAND][14] = 1.71f;
            clockMs += 100; Observe();
            CHECK(saluteCalls == (t < 4 ? 1 : t < 84 ? 2 : t < 174 ? 3 : 4));
        }
        /* The 100 ms sample must not walk the kit table. The uniqueness scan runs
         * only when a cue is due, and a duplicated kit refuses that cue. */
        {
            uintptr_t* table = (uintptr_t*)calloc(2048, sizeof *table);
            unsigned char spare[64] = {0};
            CHECK(table != NULL);
            for (int i = 0; i < 2047; ++i) table[i] = (uintptr_t)spare;
            table[2047] = (uintptr_t)kit;
            Put32(spare, 0, 123);
            Put64(manager, 0, (uintptr_t)table); Put32(manager, 8, 2048);
            memset(greetings, 0, sizeof greetings);
            state = HF_STATE_MISSION;
            SetBindPose(worldPoses);
            clockMs += 100; Observe();
            reads = 0; clockMs += 100; Observe();
            CHECK(reads < 200 && saluteCalls == 4);
            Put32(spare, 0, armor);
            SetSuperEarthSalutePose(worldPoses);
            for (int t = 0; t < 10; ++t) { clockMs += 100; Observe(); }
            CHECK(saluteCalls == 4);
            Put32(spare, 0, 123);
            memset(greetings, 0, sizeof greetings);
            reads = 0;
            for (int t = 0; t < 10; ++t) { clockMs += 100; Observe(); }
            CHECK(saluteCalls == 5 && reads > 2 * 4096 && reads < 2 * 4096 + 2000);
            Put64(manager, 0, (uintptr_t)&kitPointer); Put32(manager, 8, 1);
            free(table);
        }
        /* Both reviewed full-size chests, still no death eligibility. */
        Put32(manager, 0x96C + 12, 0x61B31723); Put32(manager, 0x9B0 + 12, 0x61B31723);
        Put32(kit, 0, 0x61B31723);
        Snapshot full = {.player=100};
        CHECK(!Armor(&full) && AppliedArmor(&full, 1));
        chestProofs[0].valid = 0;
        CHECK(!AppliedArmor(&full, 1));
        chestProofs[0].valid = 1;
    }
    /* Clean up synthetic Salute file, then verify real bundled out-of-the-box audio/stormtrooper-salute.wav! */
    CHECK(DeleteFileW(salutePath) && RemoveDirectoryW(audioDir));
    {
        const wchar_t* prodModDir = (GetFileAttributesW(L".\\yoda-torsos.json") != INVALID_FILE_ATTRIBUTES) ? L"." :
                                    (GetFileAttributesW(L"..\\yoda-torsos.json") != INVALID_FILE_ATTRIBUTES) ? L".." :
                                    L"forge-mods\\empire-lego-yoda";
        CHECK(LoadOptionalSaluteWave(prodModDir) && saluteReady && saluteAudio != NULL &&
              saluteAudioSize >= 8000u && saluteAudioSize <= 80u * 1024u);
        memset(greetings, 0, sizeof greetings);
        saluteCalls = 0;
        state = HF_STATE_SHIP;
        SetSuperEarthSalutePose(worldPoses);
        for (int t = 0; t < 10; t++) { clockMs += 100; Observe(); }
        CHECK(saluteCalls == (empireReady ? 1 : 0));
    }
    CHECK(!codeReads); /* The entity table layout is never resolved while polling. */
    LoadOptionalSaluteWave(NULL);
    empireReady = 0;
    exeBase = 0; emCell = 0; invCell = 0; sampleEvery = 0;
    free(worldPoses); free(fakeUnit); free(umGens); free(umSlots);
    free(invRecords); free(invBuckets); free(emBuckets);
    free(fakeInv); free(fakeUm); free(fakeEm); free(fakeExe);
}

static void WritePart(const wchar_t* target, const Proof* original, int gpu, int corrupt)
{
    wchar_t input[1100]; swprintf(input, 1100, L"%ls%ls", original->path, gpu ? L".gpu_resources" : L"");
    HANDLE in = OpenRead(input); CHECK(in != INVALID_HANDLE_VALUE);
    uint32_t n = original->row.d[gpu ? 2 : 0]; void* bytes = malloc(n); CHECK(bytes != NULL);
    CHECK(ReadAt(in, original->row.q[gpu ? 4 : 2], bytes, n)); CloseHandle(in);
    if (corrupt) ((unsigned char*)bytes)[0] ^= 1;
    HANDLE out = CreateFileW(target, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL); CHECK(out != INVALID_HANDLE_VALUE);
    DWORD wrote;
    if (!gpu)
    {
        unsigned char head[72] = {0}; Put32(head, 0, 0xF0000011u); Put32(head, 8, 1);
        ArchiveRow row = original->row; row.q[2] = 152; row.q[3] = row.q[4] = 0;
        CHECK(WriteFile(out, head, 72, &wrote, NULL) && wrote == 72);
        CHECK(WriteFile(out, &row, 80, &wrote, NULL) && wrote == 80);
    }
    CHECK(WriteFile(out, bytes, n, &wrote, NULL) && wrote == n); CloseHandle(out); free(bytes);
}
/* HealthManager +0x1030 map and the four-avatar cache. A populated map answers in a fixed
 * number of reads; a steady four-player poll then costs seven reads per avatar. */
static void LifeTests(void)
{
    enum { RECORDS = 16384, CAPACITY = 8 };
    static unsigned char descriptor[RECORDS][24], record[RECORDS][0x1B8];
    static uintptr_t descriptors[RECORDS];
    static const uint32_t index[5] = {100, 200, 300, 511, 400};
    uint32_t buckets[2 * CAPACITY], life;
    Reset();
    for (uint32_t i = 0; i < RECORDS; i++) { descriptors[i] = (uintptr_t)descriptor[i]; Put32(descriptor[i], 8, 5000 + i); }
    for (uint32_t i = 0; i < 2 * CAPACITY; i++) buckets[i] = UINT32_MAX;
    for (uint32_t i = 0; i < 5; i++)
    {
        /* 908 hashes onto 900 and probes past 901..903 to wrap into bucket 0. */
        uint32_t avatar = i < 4 ? 900 + i : 908, at = i < 4 ? 4 + i : 0;
        Put32(descriptor[index[i]], 8, avatar); Put32(record[index[i]], 0x19C, 10 + i);
        buckets[2 * at] = avatar; buckets[2 * at + 1] = index[i];
    }
    Put32(health, 0x1020, RECORDS); Put64(health, 0x1048, (uintptr_t)descriptors); Put64(health, 0x1058, (uintptr_t)record);
    Put64(health, 0x1030, (uintptr_t)buckets); Put32(health, 0x1038, CAPACITY);
    Put32(health, 0x103C, UINT32_MAX); Put32(health, 0x1040, 1);
    memset(lifeCache, 0, sizeof lifeCache);
    for (uint32_t i = 0; i < 4; i++)
    { reads = 0; CHECK(Life((HfMod*)&mod, 900 + i, &life) && life == 10 + i && reads <= 12); }
    for (int round = 0; round < 3; round++)
        for (uint32_t i = 0; i < 4; i++)
        {
            Put32(record[index[i]], 0x19C, 20 + i + round);
            reads = 0; CHECK(Life((HfMod*)&mod, 900 + i, &life) && life == 20 + i + round && reads == 7);
        }
    reads = 0; CHECK(Life((HfMod*)&mod, 908, &life) && life == 14 && reads <= 16);
    reads = 0; CHECK(!Life((HfMod*)&mod, 909, &life) && reads > RECORDS);
    /* A stale map entry or an unpopulated map falls back to one full scan, then the cache. */
    for (int unpopulated = 0; unpopulated < 2; unpopulated++)
    {
        memset(lifeCache, 0, sizeof lifeCache);
        if (unpopulated) Put64(health, 0x1030, 0); else buckets[2 * 5 + 1] = 7;
        reads = 0; CHECK(Life((HfMod*)&mod, 901, &life) && life == 23 && reads > RECORDS);
        reads = 0; CHECK(Life((HfMod*)&mod, 901, &life) && life == 23 && reads == 7);
    }
    /* A moved record invalidates its entry, and a duplicate entity is never accepted. */
    Put32(descriptor[index[1]], 8, 5200); Put32(descriptor[201], 8, 901); Put32(record[201], 0x19C, 1);
    CHECK(Life((HfMod*)&mod, 901, &life) && life == 1);
    reads = 0;
    CHECK(!Life((HfMod*)&mod, 909, &life) && reads == RECORDS + 32 + 5);
    Put32(descriptor[RECORDS - 1], 8, 901);
    memset(lifeCache, 0, sizeof lifeCache);
    CHECK(!Life((HfMod*)&mod, 901, &life) && !Life((HfMod*)&mod, 901, &life));
    Reset();
}

int wmain(int argc, wchar_t** argv)
{
    CHECK(argc == 4);
    HMODULE bcrypt = LoadLibraryW(L"bcrypt.dll"); CHECK(bcrypt != NULL);
    openHash = (void*)GetProcAddress(bcrypt, "BCryptOpenAlgorithmProvider"); hashBytes = (void*)GetProcAddress(bcrypt, "BCryptHash");
    CHECK(openHash && hashBytes && openHash(&sha, BCRYPT_SHA256_ALGORITHM, NULL, 0) >= 0);
    CHECK(Hash("abc", 3, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
    const wchar_t* prodModDir = (GetFileAttributesW(L".\\yoda-torsos.json") != INVALID_FILE_ATTRIBUTES) ? L"." :
                                (GetFileAttributesW(L"..\\yoda-torsos.json") != INVALID_FILE_ATTRIBUTES) ? L".." :
                                L"forge-mods\\empire-lego-yoda";
    int builtins = ScanVisuals(argv[1]);
    CHECK(builtins == 4 || builtins == 0);
    if (!builtins) {
        LoadExtraTorsos(prodModDir);
        CHECK(ScanVisuals(argv[1]) == 12);
        resetVisual = 8;
    }
    static Proof candidate[YODA_MAX_VISUALS]; memcpy(candidate, proofs, sizeof proofs);
    int first = candidate[0].valid ? 0 : 8;
    CHECK(candidate[first].valid);
    Proof source = proofs[first]; CHECK(Unchanged(&source));
    if (!first)
    {
        CHECK(visuals[0].altMainHash && visuals[0].altGpuHash && strcmp(visuals[0].mainHash, visuals[0].altMainHash) && strcmp(visuals[0].gpuHash, visuals[0].altGpuHash));
        {
            Proof probe = source;
            int isCompact = MatchesPair(&probe, visuals[0].mainHash, visuals[0].gpuHash);
            int isAlt = MatchesPair(&probe, visuals[0].altMainHash, visuals[0].altGpuHash);
            CHECK(isCompact != isAlt);
            CHECK(!MatchesPair(&probe, visuals[0].mainHash, visuals[0].altGpuHash));
            CHECK(!MatchesPair(&probe, visuals[0].altMainHash, visuals[0].gpuHash));
        }
    }
    else
    {
        CHECK(MatchesPair(&source, visuals[first].mainHash, visuals[first].gpuHash));
        CHECK(!MatchesPair(&source, visuals[0].mainHash, visuals[0].gpuHash));
    }
    CHECK(LoadDeathWave(argv[3]));
    CHECK(CreateDirectoryW(argv[2], NULL));
    wchar_t damaged[1100];
    swprintf(damaged, 1100, L"%ls\\wrong.wav", argv[2]);
    CHECK(!LoadDeathWave(damaged));
    FILE* wrong = _wfopen(damaged, L"wb");
    CHECK(wrong && fwrite((unsigned char[sizeof audio]){0}, 1, sizeof audio, wrong) == sizeof audio);
    CHECK(fclose(wrong) == 0 && !LoadDeathWave(damaged));
    CHECK(DeleteFileW(damaged) && LoadDeathWave(argv[3]));
    CHECK(ScanVisuals(argv[2]) == 0);
    wchar_t main[1100], gpu[1100], later[1100], other[1100];
    swprintf(main, 1100, L"%ls\\9ba626afa44a3aa3.patch_1", argv[2]);
    swprintf(gpu, 1100, L"%ls.gpu_resources", main);
    WritePart(main, &source, 0, 0); WritePart(gpu, &source, 1, 0);
    CHECK(ScanVisuals(argv[2]) == 1); CHECK(proofs[first].valid && Unchanged(&proofs[first]));
    WritePart(gpu, &source, 1, 1);
    CHECK(ScanVisuals(argv[2]) == 0);
    WritePart(gpu, &source, 1, 0);
    CHECK(ScanVisuals(argv[2]) == 1); CHECK(proofs[first].valid && Unchanged(&proofs[first]));
    Proof good = proofs[first];
    swprintf(later, 1100, L"%ls\\9ba626afa44a3aa3.patch_2", argv[2]);
    WritePart(later, &source, 0, 1);
    wchar_t laterGpu[1100]; swprintf(laterGpu, 1100, L"%ls.gpu_resources", later); WritePart(laterGpu, &source, 1, 0);
    CHECK(ScanVisuals(argv[2]) == 0); CHECK(DeleteFileW(later) && DeleteFileW(laterGpu));
    swprintf(other, 1100, L"%ls\\1111111111111111.patch_3", argv[2]); WritePart(other, &source, 0, 0);
    CHECK(ScanVisuals(argv[2]) == 0); CHECK(DeleteFileW(other));
    CHECK(ScanVisuals(argv[2]) == 1);
    api.size = sizeof api; api.version = 16; api.read = TestRead; api.global = Global; api.game_state = GameState; api.entity_of_network = Entity; api.log = Log;
    hf = &api; mod.api = &api;
    game = (uintptr_t)calloc(1, 0x3480000); CHECK(game != 0);
    api.module_base = Module; api.read_code = Code; api.set_status = Status;
    proven = 0; CHECK(Prove((HfMod*)&mod) && proven == 1);
    proven = 0; badPin = 1; CHECK(!Prove((HfMod*)&mod) && proven == -1);
    badPin = 0; CHECK(!Prove((HfMod*)&mod));
    sampleEvery = 0;
    for (int v = first; v < first + 4; v++)
    {
        memcpy(proofs, candidate, sizeof proofs);
        Reset(); Put32(manager, 0x96C, visuals[v].body); Put32(manager, 0x96C + 12, visuals[v].kit); Put32(kit, 0, visuals[v].kit);
        Observe(); CHECK(saved.visual == v && saved.avatar == 210); Die(); CHECK(calls == 1); Die(); CHECK(calls == 1);
    }
    memset(proofs, 0, sizeof proofs); proofs[first] = good;
    RecordedMissingDown();
    /* A manager can replace or duplicate a kit without moving the table or
     * changing its count. The cached record can still be readable. */
    {
        unsigned char otherKit[64] = {0};
        uintptr_t slots[2] = {(uintptr_t)kit, (uintptr_t)otherKit};
        Reset(); Observe(); CHECK(saved.avatar == 210 && s_kitCacheValid);
        Put32(otherKit, 0, saved.kit); Put32(otherKit, 40, 1);
        kitPointer = (uintptr_t)otherKit;
        Die(); CHECK(calls == 0);
        Observe(); CHECK(calls == 0);
        Put32(otherKit, 40, 0);
        Observe(); Die(); CHECK(calls == 1);

        Reset(); Put32(otherKit, 0, 123);
        Put64(manager, 0, (uintptr_t)slots); Put32(manager, 8, 2);
        Observe(); CHECK(saved.avatar == 210 && s_kitCacheValid);
        Put32(otherKit, 0, saved.kit);
        MarkDead(); Observe(); CHECK(calls == 0);
        Die(); CHECK(calls == 0);
        Put32(otherKit, 0, 123);
        Die(); Observe(); CHECK(calls == 1 && saluteCalls == 0);
        Reset();
    }
    /* SDK samples run before Tick. A Down callback can see health before it confirms death. */
    Reset(); Observe(); Put32(players, 0x2E0, 2); Put32(healthRecord, 0x19C, 1);
    HfPlayerEvent event = {{sizeof event, HF_ON_PLAYER_DOWN, 1}, 42, 100, 1};
    Down((HfMod*)&mod, &event, NULL); Observe(); CHECK(calls == 0);
    Put32(healthRecord, 0x19C, 2); clockMs += 100; Observe(); CHECK(calls == 1);
    Down((HfMod*)&mod, &event, NULL); CHECK(calls == 1);
    /* The SDK suppresses Down if its last sample was intermediate. An intermediate sample
     * by itself, a missing mapping and a death belonging to another avatar must stay silent. */
    Reset(); Observe(); Put32(players, 0x2E0, 1); Put32(healthRecord, 0x19C, 2);
    clockMs += 100; Observe(); CHECK(calls == 0);
    Put32(players, 0x2E0, 2); clockMs += 100; Observe(); CHECK(calls == 1);
    /* The intermediate state can bridge a missing mapping, but not a
     * different mapped avatar returning to the old, already dead tuple. */
    for (int changed = 0; changed < 2; ++changed) {
        Reset(); Observe(); CHECK(saved.avatar == 210);
        Put32(players, 0x2E0, 1);
        missingMapping = !changed; replacementAvatar = changed ? 211 : 0;
        clockMs += 100; Observe(); CHECK(calls == 0);
        missingMapping = 0; replacementAvatar = 0;
        MarkDead(); clockMs += 100; Observe(); Die();
        CHECK(calls == (changed ? 0 : 1));
        Put32(players, 0x2E0, 3); Put32(healthRecord, 0x19C, 0);
        clockMs += 100; Observe(); Die(); Observe(); CHECK(calls == 1);
    }
    Reset(); Observe(); MarkDead();
    missingMapping = 1; Observe(); CHECK(calls == 0);
    /* A temporarily missing mapping may recover. A different live binding
     * ends the old observation, even if its dead tuple comes back quickly. */
    missingMapping = 0; clockMs += 100; Observe(); Die(); CHECK(calls == 1);
    Reset(); Observe(); Put32(healthRecord, 0x19C, 2);
    clockMs += 100; Observe(); CHECK(calls == 0);
    Die(); Observe(); CHECK(calls == 1);
    /* The callback can arrive before the waiting lifecycle is visible.
     * Keep the same owner eligible, never a contradicted one. */
    for (int early = 0; early < 3; ++early) {
        Reset(); Observe();
        Put32(healthRecord, 0x19C, 2);
        if (early == 1) Put32(players, 0x3A8, 201);
        if (early == 2) replacementAvatar = 211;
        if (early) Put32(healthDesc, 8, 211);
        Down((HfMod*)&mod, &event, NULL); CHECK(calls == 0);
        Put32(players, 0x3A8, 200); replacementAvatar = 0;
        Put32(healthDesc, 8, 210);
        clockMs += 100; MarkDead(); Observe(); Die();
        CHECK(calls == (early ? 0 : 1));
    }
    /* Network swap at Down, avatar swaps at Down or poll, and avatar
     * change when health precedes the lifecycle transition. */
    for (int change = 0; change < 4; ++change) {
        Reset(); Observe(); CHECK(saved.avatar == 210);
        if (!change) Put32(players, 0x3A8, 201);
        else replacementAvatar = 211;
        Put32(healthDesc, 8, 211);
        if (change < 2) Die();
        else {
            if (change == 2) MarkDead();
            else Put32(healthRecord, 0x19C, 2); /* Health before slot lifecycle. */
            clockMs += 100; Observe();
        }
        CHECK(calls == 0);
        Put32(players, 0x3A8, 200); replacementAvatar = 0;
        Put32(healthDesc, 8, 210);
        clockMs += 100; Observe(); Die(); CHECK(calls == 0);
        Put32(players, 0x2E0, 3); Put32(healthRecord, 0x19C, 0);
        clockMs += 100; Observe(); Die(); Observe(); CHECK(calls == 1);
    }
    Reset(); Observe(); MarkDead();
    Put32(players, 0x3A8, 201); Observe(); CHECK(calls == 0 && !saved.avatar);
    Reset(); Observe(); MarkDead();
    Put64(user, 0xB398, 999); Observe(); CHECK(calls == 0 && !saved.avatar);
    Reset(); Observe(); MarkDead();
    Put32(health, 0x1020, 0); Observe(); CHECK(calls == 0);
    Reset(); Observe(); MarkDead();
    Put32(manager, 0x96C + 4, 123); Observe(); CHECK(calls == 0);
    Reset(); Observe(); MarkDead();
    clockMs += 501; Observe(); CHECK(calls == 0 && !saved.avatar);
    Reset(); Put32(manager, 0x96C + 12, 0x61B31723); Observe(); CHECK(!saved.avatar);
    Die(); Observe(); CHECK(calls == 0);
    Reset(); gameLoaded = 0; Observe(); CHECK(!saved.avatar); Loaded((HfMod*)&mod, HF_EVENT_GAME_LOADED, NULL); Observe(); CHECK(saved.avatar == 210);
    /* Loaded resolves the entity table from its four code sites, once. */
    CHECK(!emLayout.relocated && emLayout.records_offset == CD_EM_DEFAULT_OFFSET && emLayout.bounded_capacity == 2048);
    relocated = 1; codeReads = 0; Loaded((HfMod*)&mod, HF_EVENT_GAME_LOADED, NULL);
    CHECK(codeReads == 4 && emLayout.relocated && emLayout.records_offset == 0x1000 && emLayout.bounded_capacity == 4096);
    relocated = 0; Loaded((HfMod*)&mod, HF_EVENT_GAME_LOADED, NULL); CHECK(!emLayout.relocated);
    LifeTests();
    Reset(); Observe(); CHECK(saved.avatar == 210 && saved.kit == visuals[resetVisual].kit); Die(); CHECK(calls == 1); Die(); Observe(); CHECK(calls == 1);
    Reset(); Observe(); HfPlayerEvent remote = {{sizeof remote, HF_ON_PLAYER_DOWN, 1}, 42, 100, 0}; Down((HfMod*)&mod, &remote, NULL); CHECK(calls == 0);
    Reset(); Put32(manager, 0x96C + 12, 123); Observe(); Die(); CHECK(calls == 0);
    Reset(); Put32(manager, 0x96C + 4, visuals[resetVisual].kit); Put32(manager, 0x96C + 12, 123); Observe(); Die(); CHECK(calls == 0);
    Reset(); Put32(manager, 0x96C, 2); Observe(); Die(); CHECK(calls == 0);
    Reset(); Put32(kit, 40, 1); Observe(); Die(); CHECK(calls == 0);
    Reset(); Put32(manager, 0x938, 65); Observe(); CHECK(!saved.avatar);
    Reset(); Put32(playerDesc, 8, 999); Observe(); CHECK(!saved.avatar);
    Reset(); Put32(players, 0x84, 2); Put64(players, 0x2C8 + 0x38, 42); Observe(); CHECK(!saved.avatar);
    Reset(); Observe(); saved.observed = GetTickCount64() - 501; Die(); CHECK(calls == 0);
    Reset(); Observe(); Put32(manager, 0x96C + 4, 123); Die(); CHECK(calls == 0);
    Reset(); Observe(); Put32(players, 0x2E0, 2); Put32(healthRecord, 0x19C, 1);
    Down((HfMod*)&mod, &event, NULL); CHECK(calls == 0);
    Reset(); Observe(); Put32(health, 0x1020, 0); Die(); CHECK(calls == 0);
    Reset(); Observe(); event.peer = 999; Down((HfMod*)&mod, &event, NULL); CHECK(calls == 0);
    Reset(); Observe(); playback = 0; Die(); CHECK(calls == 1); playback = 1; Die(); Observe(); CHECK(calls == 1);
    Reset(); Observe(); Die(); Put32(players, 0x2E0, 3); Put32(players, 0x3A8, 201); Put32(healthDesc, 8, 211); Put32(healthRecord, 0x19C, 0); Observe(); Die(); CHECK(calls == 2);
    Reset(); Observe(); HfStateEvent changed = {{sizeof changed, HF_ON_STATE, 1}, 4, 3}; State((HfMod*)&mod, &changed, NULL); CHECK(!saved.avatar); Die(); Observe(); CHECK(calls == 0);
    Reset(); state = HF_STATE_SHIP; Observe(); CHECK(!saved.avatar); Die(); Observe(); CHECK(calls == 0);
    Reset(); proofs[first].valid = 0; Observe(); Die(); CHECK(calls == 0); proofs[first] = good;
    Reset(); Observe(); HANDLE edit = CreateFileW(gpu, FILE_APPEND_DATA, 0, NULL, OPEN_EXISTING, 0, NULL); CHECK(edit != INVALID_HANDLE_VALUE);
    DWORD wrote; CHECK(WriteFile(edit, "x", 1, &wrote, NULL)); CloseHandle(edit); CHECK(!Unchanged(&proofs[first])); Die(); Observe(); CHECK(calls == 0);

    /* 0.2.0 Co-op per-slot tests: verify local death in every slot 0..3 and silent remote slots. */
    static unsigned char slotDesc[4][24];
    memcpy(proofs, candidate, sizeof proofs);
    Reset();
    int before = checks;
    for (int cycle = 0; cycle < 64; ++cycle)
    {
        uint32_t s = cycle % 4;
        state = HF_STATE_MISSION;
        Put32(healthRecord, 0x19C, 0);
        clockMs += 100;
        Put32(players, 0x84, 4);
        for (uint32_t k = 0; k < 4; k++)
        {
            uint64_t p = (k == s) ? 42ull : (1000ull + k);
            uint32_t pl = 100u + k;
            Put64(players, 0x2C8 + 0x38 * k, p);
            Put64(players, 0xE8 + 8 * k, (uintptr_t)slotDesc[k]);
            Put32(slotDesc[k], 8, pl);
            Put32(players, 0x2E0 + 0x38 * k, 3);
            Put32(players, 0x3A8 + 0x20 * k, 200u + k);
        }
        Put64(manager, 0x948, (uintptr_t)slotDesc[s]);
        for (int mi = 0; mi < 8; mi++) mapEntries[mi] = UINT32_MAX;
        mapEntries[((100u + s) % 4u) * 2u] = 100u + s;
        mapEntries[((100u + s) % 4u) * 2u + 1u] = 0;
        Put32(healthDesc, 8, 210u + s);
        Observe();
        CHECK(saved.avatar == 210u + s && saved.slot == s && calls == cycle);
        /* Remote peer dying must stay silent. */
        uint32_t remoteSlot = (s + 1u) % 4u;
        Put32(players, 0x2E0 + 0x38 * remoteSlot, 2);
        HfPlayerEvent remoteEv = {{sizeof remoteEv, HF_ON_PLAYER_DOWN, 1}, 1000ull + remoteSlot, 100u + remoteSlot, 0};
        Down((HfMod*)&mod, &remoteEv, NULL);
        CHECK(calls == cycle);
        /* Local peer in slot s dying triggers exactly once. */
        Put32(players, 0x2E0 + 0x38 * s, 2);
        Put32(healthRecord, 0x19C, 2);
        HfPlayerEvent localEv = {{sizeof localEv, HF_ON_PLAYER_DOWN, 1}, 42ull, 100u + s, 1};
        /* A delayed local event can name the previous occupant or avatar. */
        HfPlayerEvent stale = localEv;
        stale.peer = 1000ull + s;
        Down((HfMod*)&mod, &stale, NULL);
        stale = localEv;
        stale.entity = 100u + remoteSlot;
        Down((HfMod*)&mod, &stale, NULL);
        CHECK(calls == cycle && saved.avatar == 210u + s);
        Down((HfMod*)&mod, &localEv, NULL);
        CHECK(calls == cycle + 1);
        Down((HfMod*)&mod, &localEv, NULL);
        clockMs += 100; Observe();
        CHECK(calls == cycle + 1);
        state = HF_STATE_SHIP;
        HfStateEvent leave = {.from=HF_STATE_MISSION, .to=HF_STATE_SHIP};
        State(&mod, &leave, NULL);
        Observe();
        Down((HfMod*)&mod, &localEv, NULL);
        CHECK(!saved.avatar && calls == cycle + 1);
    }
    printf("Death soak: %d checks\n", checks - before);

    /* Slot compaction survival: local peer shifts from slot 3 to slot 1 when other peers leave. */
    memcpy(proofs, candidate, sizeof proofs);
    Reset();
    Put32(players, 0x84, 4);
    for (uint32_t k = 0; k < 4; k++)
    {
        Put64(players, 0x2C8 + 0x38 * k, (k == 3) ? 42ull : (2000ull + k));
        Put64(players, 0xE8 + 8 * k, (uintptr_t)slotDesc[k]);
        Put32(slotDesc[k], 8, 300u + k);
        Put32(players, 0x2E0 + 0x38 * k, 3);
        Put32(players, 0x3A8 + 0x20 * k, 400u + k);
    }
    Put64(manager, 0x948, (uintptr_t)slotDesc[3]);
    for (int mi = 0; mi < 8; mi++) mapEntries[mi] = UINT32_MAX;
    mapEntries[(303u % 4u) * 2u] = 303u;
    mapEntries[(303u % 4u) * 2u + 1u] = 0;
    Put32(healthDesc, 8, 413u);
    Observe();
    CHECK(saved.avatar == 413u && saved.slot == 3);
    /* Compact: slots 0 and 2 leave; local peer moves to slot 1 keeping player=303, network=403. */
    Put32(players, 0x84, 2);
    Put64(players, 0x2C8 + 0x38 * 0, 2001ull); Put32(slotDesc[0], 8, 301u); Put32(players, 0x3A8 + 0x20 * 0, 401u);
    Put64(players, 0x2C8 + 0x38 * 1, 42ull);   Put32(slotDesc[1], 8, 303u); Put32(players, 0x3A8 + 0x20 * 1, 403u);
    Put32(players, 0x2E0 + 0x38 * 1, 2);
    Put32(healthRecord, 0x19C, 2);
    clockMs += 50;
    {
        HfPlayerEvent compEv = {{sizeof compEv, HF_ON_PLAYER_DOWN, 1}, 42ull, 303u, 1};
        Down((HfMod*)&mod, &compEv, NULL);
        CHECK(calls == 1 && saved.slot == 1);
    }

    /* Extensible yoda-torsos.json test + Clonedivers real staged check if present on disk. */
    {
        wchar_t jsonPath[1100];
        swprintf(jsonPath, 1100, L"%ls\\yoda-torsos.json", argv[2]);
        HANDLE jf = CreateFileW(jsonPath, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        CHECK(jf != INVALID_HANDLE_VALUE);
        const char* sampleJson =
            "{\"torsos\":["
            "{\"kit\":\"0xABCDEF01\",\"body\":0,\"unit\":\"0x1122334455667788\","
            "\"main_sha256\":\"" "4b4a641bb83575eaeb452db5ecbccefaf8e868957f994a98f0e7aa6198517bde" "\","
            "\"gpu_sha256\":\""  "e04b9b14658300e743f5377c35637cdd16578f8303616c66883ca44ca4ea58f7" "\"},"
            "{\"kit\":123,\"body\":1,\"unit\":999,\"main_sha256\":\"bad\",\"gpu_sha256\":\"bad\"}"
            "]}";
        DWORD jw = 0; CHECK(WriteFile(jf, sampleJson, (DWORD)strlen(sampleJson), &jw, NULL) && jw == strlen(sampleJson));
        CloseHandle(jf);
        LoadExtraTorsos(argv[2]);
        CHECK(visualCount == YODA_BUILTIN_VISUALS + 1);
        CHECK(visuals[visualCount - 1].kit == 0xABCDEF01u && visuals[visualCount - 1].body == 0u && visuals[visualCount - 1].unit == 0x1122334455667788ull);
        CHECK(DeleteFileW(jsonPath));

        /* Verify YODA_MAX_VISUALS == 256 capacity ceiling (8 built-ins + 248 dynamic entries, 249th rejected) */
        CHECK(YODA_MAX_VISUALS == 256);
        FILE* capf = _wfopen(jsonPath, L"wb");
        CHECK(capf != NULL);
        fprintf(capf, "{\"schema_version\":1,\"torsos\":[\n");
        for (unsigned vi = 0; vi < 250u; vi++) {
            fprintf(capf, "%s{\"kit\":\"0x%08X\",\"body\":%u,\"unit\":\"0x%016llX\","
                    "\"main_sha256\":\"4b4a641bb83575eaeb452db5ecbccefaf8e868957f994a98f0e7aa6198517bde\","
                    "\"gpu_sha256\":\"e04b9b14658300e743f5377c35637cdd16578f8303616c66883ca44ca4ea58f7\"}",
                    vi ? ",\n" : "", 0x70000000u + vi, vi & 1u, 0xD000000000000000ull + vi + 1ull);
        }
        fprintf(capf, "\n]}\n");
        fclose(capf);
        LoadExtraTorsos(argv[2]);
        CHECK(visualCount == 256u);
        CHECK(visuals[255].kit == 0x70000000u + 247u);
        CHECK(DeleteFileW(jsonPath));

        /* Validate production yoda-torsos.json (22 extra torsos, 26 active bindings) + real delta archives if present */
        {
            LoadExtraTorsos(prodModDir);
            CHECK(visualCount == YODA_BUILTIN_VISUALS + 22u);
            int total = ScanVisuals(argv[1]);
            CHECK(total == (first ? 12 : 14));
            CHECK(visualCount - YODA_RETIRED_VISUALS == 26u);
            for (int v = 4; v < 8; ++v) CHECK(!proofs[v].valid && !visuals[v].unit);
            for (size_t v = 0; v < visualCount; ++v) {
                int expected = first ? (v >= 8 && v < 20) : (v < 4 || v >= 20);
                CHECK(proofs[v].valid == expected);
            }
            if (first) {
                /* The ordinary Clone DP-40 and AF-02 bodies must never request playback. */
                for (int i = 0; i < 4; ++i) {
                    Reset();
                    uint32_t id = i < 2 ? 0xB513FD54u : 0xE9ADD047u;
                    Put32(manager, 0x96C, i & 1);
                    Put32(manager, 0x96C + 12, id); Put32(kit, 0, id);
                    Observe(); CHECK(!saved.avatar); Die(); Die(); Observe(); CHECK(calls == 0);
                }
            }
            printf("Verified %d staged LEGO torsos and pinned death WAV\n", total);
            for (size_t cv = 0; cv < visualCount; cv++) if (proofs[cv].valid) {
                CHECK(Unchanged(&proofs[cv]));
                Reset();
                Put32(manager, 0x96C, visuals[cv].body);
                Put32(manager, 0x96C + 12, visuals[cv].kit);
                Put32(kit, 0, visuals[cv].kit);
                Observe();
                CHECK(saved.visual == (int)cv && saved.avatar == 210);
                Die(); Die();
                CHECK(calls == 1);
            }
        }

        LoadExtraTorsos(NULL);
        CHECK(visualCount == YODA_BUILTIN_VISUALS);
    }

    LoadExtraTorsos(prodModDir);
    CHECK(ScanVisuals(argv[1]) == (first ? 12 : 14));
    empireReady = EmpireAssets();
    CHECK(empireReady == !first);
    RunSaluteTests(argv[2]);

    const wchar_t* optLiveDir = _wgetenv(L"YODA_TEST_LIVE_MOD_DIR");
    if (optLiveDir && *optLiveDir && GetFileAttributesW(optLiveDir) != INVALID_FILE_ATTRIBUTES)
    {
        LoadExtraTorsos(prodModDir);
        CHECK(ScanVisuals(optLiveDir) >= 4);
    }

    free((void*)game);
    printf("PASS: %d checks; 0.3.3 co-op slots 0..3, compaction, Empire + Clonedivers LEGO hashes, yoda-torsos.json, Stormtrooper Salute pose & WAV verified\n", checks);
    return 0;
}
