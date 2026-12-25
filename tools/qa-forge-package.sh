#!/usr/bin/env bash
set -euo pipefail
repo=$(cd "$(dirname "$0")/.." && pwd -P)
artifacts=$(realpath "${1:?artifacts directory}")
cd "$artifacts"
sha256sum --check SHA256SUMS
archive=Clonedivers-linux-x64.tar.gz
deb=Clonedivers-linux-x64.deb
qa=$(mktemp -d)
echo "Disposable Forge package upgrade evidence: $qa"

# Only disposable package/config fixtures: never create a Forge installation,
# import an account, enter a namespace, or start Steam/the game.
export XDG_CONFIG_HOME="$qa/preserved/config"
export XDG_DATA_HOME="$qa/data"
export XDG_CACHE_HOME="$qa/cache"
mkdir -p "$XDG_CONFIG_HOME/clonedivers" "$XDG_DATA_HOME" "$XDG_CACHE_HOME" "$qa/baseline"
fixture_forge="$qa/preserved/forge"
mkdir -p "$fixture_forge/profiles/default" "$fixture_forge/account-snapshot/default"
jq -n --arg root "$fixture_forge" '{Format:1,InstallRoot:$root,Mode:"clonedivers",DeltaSquad:false,Texture:"lighter",Droids:false,Covenant:true}' > "$XDG_CONFIG_HOME/clonedivers/forge.json"
printf '%s\n' '{"fixture":"prior Steam settings","TextureProfile":"lighter","Options":{"commandos":false,"droids":false}}' > "$XDG_CONFIG_HOME/clonedivers/settings.json"
printf '%s\n' '{"fixture":"default progression","experience":14140}' > "$fixture_forge/profiles/default/profile.json"
printf '%s\n' '{"fixture":"prior ownership receipt; not a real account attestation"}' > "$fixture_forge/profiles/default/account-import.json"
printf '%s\n' '{"fixture":"prior account seal; not a real account attestation"}' > "$fixture_forge/account-snapshot/default/seal.json"
printf '%s\n' '{"fixture":"prior profile registry","active":"default"}' > "$fixture_forge/profiles/registry.json"
preserved_manifest() {
    if find "$qa/preserved" -type l -print -quit | grep -q .; then echo 'Linked preservation fixture refused' >&2; return 1; fi
    find "$qa/preserved" -type f -print0 | sort -z | xargs -0 sha256sum
}
preserved_manifest > "$qa/preserved-before.sha256"
check_preserved() {
    preserved_manifest > "$qa/preserved-after.sha256"
    cmp "$qa/preserved-before.sha256" "$qa/preserved-after.sha256"
    echo "PASS fixture configuration/profile/receipt inventory and bytes unchanged: $1"
}
extract_checked() {
    local source=$1 target=$2
    tar -tzf "$source" > "$qa/archive-paths"
    if grep -Eq '(^/|(^|/)\.\.(/|$))' "$qa/archive-paths"; then echo 'Unsafe archive path' >&2; return 1; fi
    mkdir -p "$target"
    tar -xzf "$source" -C "$target"
    if find "$target" -type l -print -quit | grep -q .; then echo 'Unexpected archive link' >&2; return 1; fi
}
check_pair() {
    local root=$1 version=$2 expected_bridge=${3:-2.7.0}
    [[ -x "$root/clonedivers" && -f "$root/forge/LICENSE-CLONEDIVERS.txt" && -f "$root/preset.json" ]]
    [[ $(jq -r .versions.linux "$root/clonedivers-forge-channel.json") == "$version" ]]
    [[ $(jq -r .versions.bridge "$root/clonedivers-forge-channel.json") == "$expected_bridge" ]]
    [[ $(jq -r .bridgeVersion "$root/forge/companion.json") == "$expected_bridge" ]]
    [[ $(jq -r .gameBuild "$root/forge/companion.json") == 25480438 ]]
    [[ $(jq -r .control "$root/forge/companion.json") == native-linux ]]
    if [[ $version != 0.8.0 ]]; then
        cmp "$root/preset.json" "$repo/docs/forge-preset-build25480438.json"
        python3 "$repo/tools/forge-lab/package_pins.py" --staged "$root/gameplay-catalog.json"
    fi
    [[ $(sha256sum "$root/forge/HellForge.Launcher.ClonediversBridge" | cut -d' ' -f1) == $(jq -r .bridgeSha256 "$root/forge/companion.json") ]]
    "$root/forge/HellForge.Launcher.ClonediversBridge" --help > /dev/null
    "$root/clonedivers" --version | grep -Fx "Clonedivers Forge Linux $version"
    "$root/clonedivers" --help | grep -F 'Clonedivers Forge for Linux'
    "$root/clonedivers" --steam --help | grep -F 'Clonedivers Linux'
}

# Immutable public 0.8.0 identities, independently byte-verified in the release
# rollback baseline. Do not replace these with latest/feed-derived artifacts.
baseline_url=https://github.com/owendavidgoode/clonedivers/releases/download/linux-v0.8.0
curl --fail --location --retry 3 --connect-timeout 20 --max-time 300 "$baseline_url/$archive" -o "$qa/baseline/$archive"
curl --fail --location --retry 3 --connect-timeout 20 --max-time 300 "$baseline_url/$deb" -o "$qa/baseline/$deb"
[[ $(stat -c %s "$qa/baseline/$archive") == 66998882 ]]
[[ $(stat -c %s "$qa/baseline/$deb") == 60864948 ]]
printf '%s  %s\n' \
    25c1ca9960d45c3566c1ffddf4ee11ac3bc806dbefd2adf62b13ada4f3eac4cb "$qa/baseline/$archive" \
    f0d8116f2f3b97fc276c74d90084a63a5a6ce2f5198b67dea49e6d8051eab6c9 "$qa/baseline/$deb" | sha256sum --check -

extract="$qa/candidate"
portable="$qa/portable"
extract_checked "$archive" "$extract"
diff -u <(jq -S . "$extract/clonedivers-forge-channel.json") <(jq -S 'del(.url,.size,.sha256,.signature)' clonedivers-forge-channel.json)
[[ $(jq -r .url clonedivers-forge-channel.json) == "https://github.com/owendavidgoode/clonedivers/releases/download/linux-v2.7.0/$archive" ]]
[[ $(jq -r .size clonedivers-forge-channel.json) == $(stat -c %s "$archive") ]]
[[ $(jq -r .sha256 clonedivers-forge-channel.json) == $(sha256sum "$archive" | cut -d' ' -f1) ]]
if jq -e 'has("signature")' clonedivers-forge-channel.json > /dev/null; then
    python3 - clonedivers-forge-channel.json "$qa" <<'PY'
import base64, json, pathlib, subprocess, sys

channel = json.loads(pathlib.Path(sys.argv[1]).read_text(encoding="utf-8"))
scratch = pathlib.Path(sys.argv[2])
sig_b64 = channel.get("signature")
if not isinstance(sig_b64, str) or not sig_b64.strip():
    raise SystemExit("Forge channel signature field is empty or non-string")
raw_sig = base64.b64decode(sig_b64.strip(), validate=True)
if len(raw_sig) != 64:
    raise SystemExit(f"Expected 64-byte IEEE-P1363 P-256 signature, got {len(raw_sig)}")

def asn1_uint(b: bytes) -> bytes:
    b = b.lstrip(b"\x00") or b"\x00"
    if b[0] & 0x80:
        b = b"\x00" + b
    return bytes([0x02, len(b)]) + b

der_body = asn1_uint(raw_sig[:32]) + asn1_uint(raw_sig[32:])
der_sig = bytes([0x30, len(der_body)]) + der_body

pub_pem = (
    "-----BEGIN PUBLIC KEY-----\n"
    "MFkwEwYHKoZIzj0CAQYIKoZIzj0DAQcDQgAEWawN8GbKwKWtHL0bC35cQTFsSsFp\n"
    "T2hiNV4Cc7zsvGGB30lnCAd+Y6v+GJalEoyjx96NeTE6Voo1WvlOmnjKsg==\n"
    "-----END PUBLIC KEY-----\n"
)
ver = channel["versions"]["linux"]
url = channel["url"]
size = int(channel["size"])
sha = str(channel["sha256"]).strip().lower()
canonical = f"clonedivers-release-v1|forge|{ver}|{url}|{size}|{sha}".encode("utf-8")

pub_file = scratch / "release-pub.pem"
sig_file = scratch / "release-sig.der"
msg_file = scratch / "release-msg.bin"
pub_file.write_text(pub_pem, encoding="ascii")
sig_file.write_bytes(der_sig)
msg_file.write_bytes(canonical)
subprocess.run(
    ["openssl", "dgst", "-sha256", "-verify", str(pub_file), "-signature", str(sig_file), str(msg_file)],
    check=True,
)
PY
fi
check_pair "$extract" 2.7.0 2.7.0
check_preserved 'fresh portable candidate'

# Upgrade the same portable directory from the real old package. Check the
# actual new executable/companion bytes, not just a version string.
extract_checked "$qa/baseline/$archive" "$portable"
check_pair "$portable" 0.8.0 0.4.0
check_preserved 'portable 0.8.0'
extract_checked "$archive" "$portable"
check_pair "$portable" 2.7.0 2.7.0
for file in clonedivers forge/companion.json forge/HellForge.Launcher.ClonediversBridge clonedivers-forge-channel.json preset.json; do
    cmp "$extract/$file" "$portable/$file"
done
check_preserved 'portable 0.8.0 -> 2.7.0 overlay upgrade'

[[ $(dpkg-deb -f "$deb" Package) == clonedivers && $(dpkg-deb -f "$deb" Version) == 2.7.0 && $(dpkg-deb -f "$deb" Architecture) == amd64 ]]
[[ $(dpkg-deb -f "$qa/baseline/$deb" Package) == clonedivers && $(dpkg-deb -f "$qa/baseline/$deb" Version) == 0.8.0 && $(dpkg-deb -f "$qa/baseline/$deb" Architecture) == amd64 ]]
sudo apt-get update -qq
sudo apt-get install -y "$qa/baseline/$deb"
[[ $(dpkg-query -W -f='${Status} ${Version}' clonedivers) == 'install ok installed 0.8.0' ]]
check_pair /usr/lib/clonedivers 0.8.0 0.4.0
/usr/bin/clonedivers --version | grep -Fx 'Clonedivers Forge Linux 0.8.0'
check_preserved 'deb 0.8.0 installed'
sudo apt-get install -y "$artifacts/$deb"
[[ $(dpkg-query -W -f='${Status} ${Version}' clonedivers) == 'install ok installed 2.7.0' ]]
check_pair /usr/lib/clonedivers 2.7.0 2.7.0
/usr/bin/clonedivers --version | grep -Fx 'Clonedivers Forge Linux 2.7.0'
/usr/bin/clonedivers --help | grep -F 'Clonedivers Forge for Linux'
/usr/bin/clonedivers --steam --help | grep -F 'Clonedivers Linux'
dpkg-deb -x "$deb" "$qa/deb-expected"
cmp "$qa/deb-expected/usr/bin/clonedivers" /usr/bin/clonedivers
for file in clonedivers forge/companion.json forge/HellForge.Launcher.ClonediversBridge clonedivers-forge-channel.json preset.json; do
    cmp "$extract/$file" "/usr/lib/clonedivers/$file"
done
check_preserved 'deb 0.8.0 -> 2.7.0 apt upgrade'
if apt-cache show passt 2>/dev/null | grep -q '^Package: passt$'; then command -v pasta; else echo 'This distribution lacks passt: real co-op stays blocked by the launcher preflight.'; fi
command -v python3

# Use a fresh desktop config so startup cannot discover the preservation fixture.
smoke="$artifacts/gui-smoke"
mkdir -p "$smoke" "$qa/gui/config" "$qa/gui/data" "$qa/gui/cache"
export XDG_CONFIG_HOME="$qa/gui/config"
export XDG_DATA_HOME="$qa/gui/data"
export XDG_CACHE_HOME="$qa/gui/cache"
smoke_failure() {
    echo "$1" >&2
    cat "$smoke"/*.stderr >&2
    exit 1
}
preview_status=0
timeout 20s xvfb-run -a /usr/bin/clonedivers --forge-preview ready --forge-render "$smoke" > "$smoke/preview.stdout" 2> "$smoke/preview.stderr" || preview_status=$?
[[ "$preview_status" == 0 ]] || smoke_failure "Forge preview exited $preview_status (expected 0)."
png="$smoke/forge-ready-clonedivers-1.png"
[[ -f "$png" && $(stat -c %s "$png") -gt 10240 ]] || smoke_failure 'Forge preview did not write a PNG larger than 10 KB.'
gui_status=0
timeout 20s xvfb-run -a /usr/bin/clonedivers --gui > "$smoke/gui.stdout" 2> "$smoke/gui.stderr" || gui_status=$?
[[ "$gui_status" == 124 ]] || smoke_failure "Forge GUI exited $gui_status (expected timeout status 124)."
if grep -Eiq 'could not open|unhandled[[:space:]-]*exception' "$smoke/gui.stderr"; then
    smoke_failure 'Forge GUI stderr contains a desktop startup or unhandled-exception failure.'
fi
echo 'PASS Forge preview PNG larger than 10 KB and installed Forge GUI alive for 20 seconds under xvfb.'
echo 'Forge portable/deb 0.8.0 -> 2.7.0 package upgrade, preserved fixture bytes, default/Steam routing and exact launcher/companion pairing passed.'
echo 'Version/help and headless desktop startup/render ran: settings migration, real account ownership, gameplay, Proton and multiplayer remain unqualified.'
