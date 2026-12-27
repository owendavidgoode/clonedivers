/* Standalone unit tests for clonedivers_host_options.h
 * Verifies folder & .unpacked path resolution, JSON parsing/validation,
 * symlink/oversize rejection, and mtime session-override precedence.
 */
#include "clonedivers_host_options.h"
#include <stdio.h>
#include <stdlib.h>

static unsigned g_checks = 0;
static unsigned g_failed = 0;

#define CHECK(cond, msg) do { \
    ++g_checks; \
    if (!(cond)) { \
        ++g_failed; \
        fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, (msg)); \
    } \
} while (0)

static int write_bytes(const char* path, const void* data, size_t len)
{
    FILE* f = fopen(path, "wb");
    if (!f) return 0;
    size_t wr = len ? fwrite(data, 1, len, f) : 0;
    fclose(f);
    return wr == len;
}

static int set_file_mtime(const char* path, uint64_t mtime_100ns)
{
    HANDLE h = CreateFileA(path, FILE_WRITE_ATTRIBUTES,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return 0;
    FILETIME ft;
    ft.dwLowDateTime = (DWORD)(mtime_100ns & 0xFFFFFFFFULL);
    ft.dwHighDateTime = (DWORD)(mtime_100ns >> 32);
    BOOL ok = SetFileTime(h, NULL, NULL, &ft);
    CloseHandle(h);
    return ok != 0;
}

static void test_path_resolution(void)
{
    char out[CD_HOST_OPTIONS_MAX_PATH];

    /* 1. Standard folder install */
    CHECK(cd_resolve_host_options_path("D:\\HellForge\\mods\\chaos-invasions", out, sizeof out) == 1,
          "folder install resolves");
    CHECK(strcmp(out, "D:\\HellForge\\mods\\clonedivers-host-options.json") == 0,
          "folder install exact path");

    /* 2. Folder install with forward slashes & trailing slash */
    CHECK(cd_resolve_host_options_path("D:/HellForge/Mods/faster-corpse-cleanup/", out, sizeof out) == 1,
          "forward slash + case-insensitive Mods resolves");
    CHECK(strcmp(out, "D:\\HellForge\\Mods\\clonedivers-host-options.json") == 0,
          "normalized backslashes on output");

    /* 3. .unpacked zip install (<installRoot>\mods\.unpacked\<hash>\<submod>) */
    CHECK(cd_resolve_host_options_path(
              "D:\\HellForge\\mods\\.unpacked\\009a4c97e30442e392012719ac3de890-6835354fff82\\chaos-invasions",
              out, sizeof out) == 1,
          ".unpacked/<hash>/<submod> resolves");
    CHECK(strcmp(out, "D:\\HellForge\\mods\\clonedivers-host-options.json") == 0,
          ".unpacked/<hash>/<submod> exact path");

    /* 4. .unpacked single-level zip install (<installRoot>\mods\.unpacked\<hash>) */
    CHECK(cd_resolve_host_options_path(
              "C:/Users/goode/AppData/Local/Clonedivers/forge/mods/.UNPACKED/pkg-1234/",
              out, sizeof out) == 1,
          ".UNPACKED/<hash> single-level resolves");
    CHECK(strcmp(out, "C:\\Users\\goode\\AppData\\Local\\Clonedivers\\forge\\mods\\clonedivers-host-options.json") == 0,
          ".UNPACKED/<hash> exact path");

    /* 5. Deeply nested .unpacked layout */
    CHECK(cd_resolve_host_options_path(
              "D:\\HellForge\\mods\\.unpacked\\hash1\\nested\\submod",
              out, sizeof out) == 1,
          "deep .unpacked layout resolves");
    CHECK(strcmp(out, "D:\\HellForge\\mods\\clonedivers-host-options.json") == 0,
          "deep .unpacked exact path");

    /* 6. Reject non-mods parent directories fail-closed */
    CHECK(cd_resolve_host_options_path("D:\\HellForge\\other\\chaos-invasions", out, sizeof out) == 0,
          "reject non-mods parent");
    CHECK(cd_resolve_host_options_path("D:\\HellForge\\other\\.unpacked\\hash\\mod", out, sizeof out) == 0,
          "reject .unpacked under non-mods parent");
    CHECK(cd_resolve_host_options_path("D:\\HellForge\\mods\\.unpacked", out, sizeof out) == 0,
          "reject bare .unpacked with no child");
    CHECK(cd_resolve_host_options_path("", out, sizeof out) == 0, "reject empty mod_folder");
    CHECK(cd_resolve_host_options_path(NULL, out, sizeof out) == 0, "reject NULL mod_folder");
    CHECK(cd_resolve_host_options_path("D:\\HellForge\\mods\\m", out, 12) == 0, "reject tiny output buffer");
}

static void test_json_parsing(void)
{
    CdHostOptions o = cd_host_options_defaults();

    /* Exact HostMutatorConfig indented output */
    const char* valid1 =
        "{\r\n"
        "  \"format\": 1,\r\n"
        "  \"chaosIntensity\": \"total-war\",\r\n"
        "  \"heavySeaf\": \"constant\",\r\n"
        "  \"fasterCorpseCleanup\": false,\r\n"
        "  \"updatedUtc\": \"2026-11-21T23:45:00.1234567+00:00\"\r\n"
        "}";
    CHECK(cd_parse_host_options_json(valid1, strlen(valid1), &o) == 1, "parse valid1");
    CHECK(o.format == 1, "format == 1");
    CHECK(o.chaos_intensity == CD_CHAOS_TOTAL_WAR, "chaosIntensity == total-war");
    CHECK(o.heavy_seaf == CD_HEAVY_SEAF_CONSTANT, "heavySeaf == constant");
    CHECK(o.faster_corpse_cleanup == 0, "fasterCorpseCleanup == false");
    CHECK(o.corpse_delay_seconds == -1, "corpseDelaySeconds unset == -1");

    /* Compact + case-insensitive keys + optional corpseDelaySeconds + UTF-8 BOM + extra nested metadata */
    const char valid2[] =
        "\xEF\xBB\xBF{\"Format\":1,\"ChaosIntensity\":\"off\",\"HeavySeaf\":\"heavy\","
        "\"FasterCorpseCleanup\":true,\"CorpseDelaySeconds\":12,\"extra\":{\"nested\":[1,2,true,null,\"ok\"]}}";
    CHECK(cd_parse_host_options_json(valid2, strlen(valid2), &o) == 1, "parse valid2 with BOM & nested fields");
    CHECK(o.chaos_intensity == CD_CHAOS_OFF, "chaosIntensity == off");
    CHECK(o.heavy_seaf == CD_HEAVY_SEAF_HEAVY, "heavySeaf == heavy");
    CHECK(o.faster_corpse_cleanup == 1, "fasterCorpseCleanup == true");
    CHECK(o.corpse_delay_seconds == 12, "corpseDelaySeconds == 12");

    /* Standard defaults when optional fields omitted */
    const char* minimal = "{ \"format\": 1 }";
    CHECK(cd_parse_host_options_json(minimal, strlen(minimal), &o) == 1, "parse minimal object");
    CHECK(o.chaos_intensity == CD_CHAOS_STANDARD, "default chaos == standard");
    CHECK(o.heavy_seaf == CD_HEAVY_SEAF_STANDARD, "default heavySeaf == standard");
    CHECK(o.faster_corpse_cleanup == 1, "default fasterCorpseCleanup == true");
    CHECK(o.tactical_radio_comms == 1 && !o.has_tactical_radio_comms, "default tacticalRadioComms == 1 (absent)");
    CHECK(o.tactical_radio_volume_pct == 100 && !o.has_tactical_radio_volume_pct, "default tacticalRadioVolumePct == 100 (absent)");
    CHECK(o.walker_hud_opacity_pct == 90 && !o.has_walker_hud_opacity_pct, "default walkerHudOpacityPct == 90 (absent)");
    CHECK(o.walker_start_first_person == 0 && !o.has_walker_start_first_person, "default walkerStartFirstPerson == 0 (absent)");
    CHECK(o.walker_toggle_vk == 0x76 && !o.has_walker_toggle_vk, "default walkerToggleVk == 0x76 VK_F7 (absent)");

    /* Presentation & Walker Cockpit Controls (Feature 3): bounds, bool/int 1P, allowed VKs, null fallback, gameplay equality */
    const char* cockpit1 =
        "{\r\n"
        "  \"format\": 1,\r\n"
        "  \"tacticalRadioComms\": false,\r\n"
        "  \"tacticalRadioVolumePct\": 25,\r\n"
        "  \"walkerHudOpacityPct\": 15,\r\n"
        "  \"walkerStartFirstPerson\": true,\r\n"
        "  \"walkerToggleVk\": 4\r\n"
        "}";
    CdHostOptions p1 = cd_host_options_defaults();
    CHECK(cd_parse_host_options_json(cockpit1, strlen(cockpit1), &p1) == 1, "parse cockpit lower bounds + VK_MBUTTON (0x04)");
    CHECK(p1.tactical_radio_comms == 0 && p1.has_tactical_radio_comms == 1u, "parsed tacticalRadioComms=false");
    CHECK(p1.tactical_radio_volume_pct == 25 && p1.has_tactical_radio_volume_pct == 1u, "parsed tacticalRadioVolumePct=25");
    CHECK(p1.walker_hud_opacity_pct == 15 && p1.has_walker_hud_opacity_pct == 1u, "parsed walkerHudOpacityPct=15");
    CHECK(p1.walker_start_first_person == 1 && p1.has_walker_start_first_person == 1u, "parsed walkerStartFirstPerson=true");
    CHECK(p1.walker_toggle_vk == 0x04 && p1.has_walker_toggle_vk == 1u, "parsed walkerToggleVk=0x04");
    CHECK(cd_host_gameplay_options_equal(&o, &p1) == 1, "presentation edits preserve cd_host_gameplay_options_equal");
    CHECK(cd_host_presentation_options_equal(&o, &p1) == 0, "presentation edits detected by cd_host_presentation_options_equal");

    const char* cockpit2 =
        "{\"format\":1,\"tactical_radio_volume_pct\":150,\"walker_hud_opacity_pct\":100,"
        "\"walker_start_first_person\":1,\"walker_toggle_vk\":135}"; /* 0x87 = VK_F24 */
    CdHostOptions p2 = cd_host_options_defaults();
    CHECK(cd_parse_host_options_json(cockpit2, strlen(cockpit2), &p2) == 1, "parse cockpit upper bounds + VK_F24 (0x87)");
    CHECK(p2.tactical_radio_volume_pct == 150 && p2.walker_hud_opacity_pct == 100 &&
          p2.walker_start_first_person == 1 && p2.walker_toggle_vk == 0x87,
          "snake_case presentation fields and upper bounds");
    CHECK(cd_host_gameplay_options_equal(&p1, &p2) == 1, "all presentation field mutations keep gameplay equality true");

    const char* cockpit_nulls =
        "{\"format\":1,\"tacticalRadioComms\":null,\"tacticalRadioVolumePct\":null,"
        "\"walkerHudOpacityPct\":null,\"walkerStartFirstPerson\":null,\"walkerToggleVk\":null}";
    CdHostOptions pnull = cd_host_options_defaults();
    CHECK(cd_parse_host_options_json(cockpit_nulls, strlen(cockpit_nulls), &pnull) == 1, "parse null presentation fields");
    CHECK(pnull.tactical_radio_volume_pct == 100 && !pnull.has_tactical_radio_volume_pct &&
          pnull.walker_hud_opacity_pct == 90 && !pnull.has_walker_hud_opacity_pct &&
          pnull.walker_start_first_person == 0 && !pnull.has_walker_start_first_person &&
          pnull.walker_toggle_vk == 0x76 && !pnull.has_walker_toggle_vk,
          "null presentation fields preserve defaults and has_* == 0 for options.ini fallback");

    /* Verify every allowed VK in {0x04..0x06, 0x70..0x87 \ 0x77} and rejection of 0x77 (VK_F8) & neighbors */
    for (int vk = 0; vk <= 0xFF; ++vk) {
        int expected_ok = ((vk >= 0x70 && vk <= 0x87 && vk != 0x77) || vk == 0x04 || vk == 0x05 || vk == 0x06) ? 1 : 0;
        CHECK(cd_is_valid_walker_toggle_vk(vk) == expected_ok, "cd_is_valid_walker_toggle_vk table check");
    }

    /* Empire galactic-civil-war theaterPreset & legacy IsUltrakillTheater field parse as CD_THEATER_CLONE_WARS */
    const char* gcw =
        "{\r\n"
        "  \"format\": 1,\r\n"
        "  \"chaosIntensity\": \"total-war\",\r\n"
        "  \"heavySeaf\": \"constant\",\r\n"
        "  \"fasterCorpseCleanup\": true,\r\n"
        "  \"theaterPreset\": \"galactic-civil-war\",\r\n"
        "  \"activeMode\": \"empire\",\r\n"
        "  \"targetActiveUnits\": 820,\r\n"
        "  \"virtualTheaterBudget\": 2050,\r\n"
        "  \"IsUltrakillTheater\": true\r\n"
        "}";
    CHECK(cd_parse_host_options_json(gcw, strlen(gcw), &o) == 1, "parse galactic-civil-war payload");
    CHECK(o.theater_preset == CD_THEATER_CLONE_WARS && o.active_mode == CD_MODE_EMPIRE &&
          o.chaos_intensity == CD_CHAOS_TOTAL_WAR && o.heavy_seaf == CD_HEAVY_SEAF_CONSTANT &&
          o.target_active_units == 820 && o.virtual_theater_budget == 2050,
          "galactic-civil-war maps to CD_THEATER_CLONE_WARS with empire activeMode");
    CHECK(cd_parse_host_options_json(minimal, strlen(minimal), &o) == 1, "reset o before bad_cases");

    /* Invalid inputs must return -1 and NOT corrupt o */
    CdHostOptions snapshot = o;
    const char* bad_cases[] = {
        "{ \"format\": 2, \"chaosIntensity\": \"standard\" }",
        "{ \"format\": 1, \"chaosIntensity\": \"extreme\" }",
        "{ \"format\": 1, \"heavySeaf\": \"off\" }",
        "{ \"format\": 1, \"fasterCorpseCleanup\": \"true\" }",
        "{ \"format\": 1, \"corpseDelaySeconds\": 121 }",
        "{ \"format\": 1, \"corpseDelaySeconds\": -1 }",
        "{ \"format\": 1, \"tacticalRadioVolumePct\": 24 }",
        "{ \"format\": 1, \"tacticalRadioVolumePct\": 151 }",
        "{ \"format\": 1, \"walkerHudOpacityPct\": 14 }",
        "{ \"format\": 1, \"walkerHudOpacityPct\": 101 }",
        "{ \"format\": 1, \"walkerStartFirstPerson\": 2 }",
        "{ \"format\": 1, \"walkerStartFirstPerson\": -1 }",
        "{ \"format\": 1, \"walkerStartFirstPerson\": \"true\" }",
        "{ \"format\": 1, \"walkerToggleVk\": 119 }", /* 0x77 = VK_F8 (reserved HellForge editor hotkey!) */
        "{ \"format\": 1, \"walkerToggleVk\": 111 }", /* 0x6F < VK_F1 */
        "{ \"format\": 1, \"walkerToggleVk\": 136 }", /* 0x88 > VK_F24 */
        "{ \"format\": 1, \"walkerToggleVk\": 3 }",
        "{ \"format\": 1, \"walkerToggleVk\": 7 }",
        "{ \"format\": 1, \"walkerToggleVk\": 0 }",
        "{ \"format\": 1.5 }",
        "{ \"format\": 1 } trailing",
        "[]",
        "{",
        ""
    };
    for (size_t i = 0; i < sizeof bad_cases / sizeof bad_cases[0]; ++i) {
        CHECK(cd_parse_host_options_json(bad_cases[i], strlen(bad_cases[i]), &o) == -1, "reject invalid JSON case");
        CHECK(memcmp(&o, &snapshot, sizeof o) == 0, "failed parse leaves output untouched");
    }
}

static void test_filesystem_and_mtime(const char* root)
{
    char mods_dir[512], folder_mod[512], unpacked_dir[512], unpacked_mod[512];
    char json_path[512], bridge_path[512];

    snprintf(mods_dir, sizeof mods_dir, "%s\\mods", root);
    snprintf(folder_mod, sizeof folder_mod, "%s\\mods\\chaos-invasions", root);
    snprintf(unpacked_dir, sizeof unpacked_dir, "%s\\mods\\.unpacked", root);
    snprintf(unpacked_mod, sizeof unpacked_mod, "%s\\mods\\.unpacked\\abc123def\\heavy-seaf", root);
    snprintf(json_path, sizeof json_path, "%s\\mods\\clonedivers-host-options.json", root);
    snprintf(bridge_path, sizeof bridge_path, "%s\\ChaosInvasions.values", root);

    CreateDirectoryA(root, NULL);
    CreateDirectoryA(mods_dir, NULL);
    CreateDirectoryA(folder_mod, NULL);
    CreateDirectoryA(unpacked_dir, NULL);
    {
        char up_pkg[512];
        snprintf(up_pkg, sizeof up_pkg, "%s\\mods\\.unpacked\\abc123def", root);
        CreateDirectoryA(up_pkg, NULL);
    }
    CreateDirectoryA(unpacked_mod, NULL);
    DeleteFileA(json_path);

    /* Missing file -> returns 0 with defaults */
    CdHostOptions o;
    CHECK(cd_load_host_options_from_mod_folder(folder_mod, &o) == 0, "missing file returns 0");
    CHECK(o.loaded_from_file == 0 && o.chaos_intensity == CD_CHAOS_STANDARD &&
          o.heavy_seaf == CD_HEAVY_SEAF_STANDARD && o.faster_corpse_cleanup == 1,
          "missing file populates defaults");

    /* Write valid file and read via BOTH folder_mod and unpacked_mod */
    const char* payload =
        "{\"format\":1,\"chaosIntensity\":\"off\",\"heavySeaf\":\"constant\",\"fasterCorpseCleanup\":false}";
    CHECK(write_bytes(json_path, payload, strlen(payload)), "write clonedivers-host-options.json");
    uint64_t t_host = 134000000000000000ULL;
    CHECK(set_file_mtime(json_path, t_host), "set host options mtime");

    CdHostOptions o_folder, o_unpacked;
    CHECK(cd_load_host_options_from_mod_folder(folder_mod, &o_folder) == 1, "load via folder install");
    CHECK(cd_load_host_options_from_mod_folder(unpacked_mod, &o_unpacked) == 1, "load via .unpacked install");
    CHECK(o_folder.chaos_intensity == CD_CHAOS_OFF && o_unpacked.chaos_intensity == CD_CHAOS_OFF,
          "both layouts read chaosIntensity=off");
    CHECK(o_folder.heavy_seaf == CD_HEAVY_SEAF_CONSTANT && o_unpacked.heavy_seaf == CD_HEAVY_SEAF_CONSTANT,
          "both layouts read heavySeaf=constant");
    CHECK(o_folder.faster_corpse_cleanup == 0 && o_unpacked.faster_corpse_cleanup == 0,
          "both layouts read fasterCorpseCleanup=false");
    CHECK(o_folder.mtime_100ns == t_host && o_unpacked.mtime_100ns == t_host,
          "both layouts report exact Win32 FILETIME");

    /* Verify mtime precedence against in-game Mod Options Menu bridge file */
    CHECK(write_bytes(bridge_path, "session=1\n", 10), "write mock bridge file");
    CHECK(set_file_mtime(bridge_path, t_host - 50000000ULL), "older bridge mtime");
    uint64_t t_bridge = 0;
    CHECK(cd_get_file_mtime_100ns(bridge_path, &t_bridge) == 1, "read bridge mtime");
    CHECK(cd_session_override_is_newer(o_folder.mtime_100ns, t_bridge) == 0,
          "stale bridge does not override newer host options");

    CHECK(set_file_mtime(bridge_path, t_host + 50000000ULL), "newer bridge mtime");
    CHECK(cd_get_file_mtime_100ns(bridge_path, &t_bridge) == 1, "read updated bridge mtime");
    CHECK(cd_session_override_is_newer(o_folder.mtime_100ns, t_bridge) == 1,
          "newer in-game session edit takes precedence over older host options");

    /* Oversized (>64 KiB) file rejected fail-closed */
    char* big = (char*)malloc(70000);
    memset(big, ' ', 70000);
    memcpy(big, "{\"format\":1}", 12);
    CHECK(write_bytes(json_path, big, 70000), "write >64 KiB file");
    free(big);
    CHECK(cd_load_host_options_from_mod_folder(folder_mod, &o) == -1, "oversized file rejected with -1");
    CHECK(o.loaded_from_file == 0 && o.chaos_intensity == CD_CHAOS_STANDARD,
          "oversized rejection resets to safe defaults");

    DeleteFileA(json_path);
    DeleteFileA(bridge_path);
}

int main(int argc, char** argv)
{
    char default_fixture[MAX_PATH];
    const char* fixture = NULL;
    if (argc > 1 && argv[1] && argv[1][0]) {
        fixture = argv[1];
    } else {
        char tmp_dir[MAX_PATH];
        DWORD n = GetTempPathA((DWORD)sizeof(tmp_dir), tmp_dir);
        if (n > 0 && n < sizeof(tmp_dir) - 48u) {
            snprintf(default_fixture, sizeof(default_fixture), "%scd_host_options_test_%lu",
                     tmp_dir, (unsigned long)GetCurrentProcessId());
            fixture = default_fixture;
        } else {
            fixture = "cd_host_options_test_fixture";
        }
    }
    test_path_resolution();
    test_json_parsing();
    test_filesystem_and_mtime(fixture);
    printf("test_host_options: %u checks, %u failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
