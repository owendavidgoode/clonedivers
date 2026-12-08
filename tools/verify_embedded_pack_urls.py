#!/usr/bin/env python3
"""Verify 100% of release tags and asset URLs referenced by embedded pack manifests.

Unlike sampled checks (first/middle/last), this inspects EVERY file entry in EVERY
embedded appearance pack manifest (Clones + Empire) and verifies that:
  1. Zero hf-mod.com or non-HTTPS URLs exist.
  2. Every referenced GitHub Release tag exists and is published.
  3. Every referenced asset filename exists on that release with the EXACT expected
     byte length (if the manifest records `size`).
  4. Any non-GitHub-Release HTTPS URL is verified via HTTP HEAD/Range.

Uses the GitHub Releases API (one call per unique release tag, typically ~5-15 calls
total for 1,300+ pack files), with optional GITHUB_TOKEN/GH_TOKEN for higher rate limits
and automatic HTTP HEAD fallback if API rate-limited.
"""
from __future__ import annotations

import argparse
import json
import os
import re
import sys
import urllib.error
import urllib.parse
import urllib.request
from pathlib import Path

from tools.nightly_manifest_inputs import embedded_manifests

USER_AGENT = "Clonedivers-PackUrlVerifier/1.0 (+https://github.com/owendavidgoode/clonedivers)"
GH_RELEASE_DL_RE = re.compile(
    r"^https://github\.com/(?P<owner>[^/]+)/(?P<repo>[^/]+)/releases/download/(?P<tag>[^/]+)/(?P<asset>[^/?#]+)$"
)


def parse_github_release_url(url: str) -> tuple[str, str, str, str] | None:
    m = GH_RELEASE_DL_RE.match(url)
    if not m:
        return None
    return (
        m.group("owner"),
        m.group("repo"),
        urllib.parse.unquote(m.group("tag")),
        urllib.parse.unquote(m.group("asset")),
    )


def collect_pack_entries(root: Path, pack_paths: list[str]) -> tuple[list[dict], list[str]]:
    """Return (entries, static_failures) for all files in the given pack manifests."""
    entries: list[dict] = []
    failures: list[str] = []
    for rel in pack_paths:
        p = root / rel
        data = json.loads(p.read_text(encoding="utf-8"))
        files = (data.get("pack") or {}).get("files") or []
        if not files:
            failures.append(f"{rel}: pack has 0 files")
            continue
        for idx, entry in enumerate(files):
            url = entry.get("url") or ""
            raw_size = entry.get("size")
            size_int = int(raw_size) if raw_size is not None else 0
            expected = size_int if size_int > 0 else None
            rel_path = entry.get("name") or entry.get("path") or f"index {idx}"
            ctx = f"{Path(rel).name} [{rel_path}]"
            if not url and size_int == 0:
                # 0-byte empty .stream/.gpu_resources stubs are materialized locally without a download URL.
                continue
            if not url or not url.startswith("https://"):
                failures.append(f"{ctx}: invalid or non-HTTPS URL ({url!r})")
                continue
            host = urllib.parse.urlparse(url).hostname or ""
            if host == "hf-mod.com" or host.endswith(".hf-mod.com") or "hf-mod.com" in url.lower():
                failures.append(f"{ctx}: forbidden hf-mod.com URL ({url})")
                continue
            entries.append({"context": ctx, "url": url, "expected": expected, "manifest": Path(rel).name})
    return entries, failures


def fetch_github_release_assets(owner: str, repo: str, tag: str, token: str | None = None) -> dict[str, int] | None:
    """Return {asset_name: size_bytes} for a published GitHub release, or None on 404.
    Raises urllib.error.HTTPError for rate-limit (403/429) or server errors."""
    api_url = f"https://api.github.com/repos/{owner}/{repo}/releases/tags/{urllib.parse.quote(tag, safe='')}"
    headers = {
        "User-Agent": USER_AGENT,
        "Accept": "application/vnd.github+json",
    }
    if token:
        headers["Authorization"] = f"Bearer {token}"
    req = urllib.request.Request(api_url, headers=headers)
    try:
        with urllib.request.urlopen(req, timeout=25) as resp:
            payload = json.loads(resp.read().decode("utf-8"))
    except urllib.error.HTTPError as e:
        if e.code == 404:
            return None
        raise
    if payload.get("draft"):
        return None
    assets: dict[str, int] = {}
    for a in payload.get("assets") or []:
        name = a.get("name")
        if name:
            assets[name] = int(a.get("size") or 0)
    return assets


def head_probe_url(url: str, expected: int | None) -> tuple[bool, str]:
    req = urllib.request.Request(
        url,
        method="HEAD",
        headers={"User-Agent": USER_AGENT, "Accept-Encoding": "identity"},
    )
    try:
        with urllib.request.urlopen(req, timeout=25) as resp:
            cl = resp.headers.get("Content-Length")
            actual = int(cl) if cl is not None else None
            if resp.status == 200 and (expected is None or actual is not None):
                if expected is not None and actual != expected:
                    return False, f"Content-Length mismatch: expected {expected}, got {actual}"
                return True, f"HTTP 200 (Content-Length={actual})"
    except urllib.error.HTTPError as e:
        if e.code not in (403, 405):
            return False, f"HTTP {e.code} {e.reason}"
    except Exception as e:
        return False, str(e)

    # Fallback: GET Range bytes=0-0 when HEAD is disallowed or omits Content-Length.
    rreq = urllib.request.Request(
        url,
        method="GET",
        headers={"User-Agent": USER_AGENT, "Range": "bytes=0-0", "Accept-Encoding": "identity"},
    )
    try:
        with urllib.request.urlopen(rreq, timeout=25) as resp:
            cr = resp.headers.get("Content-Range") or ""
            m = re.search(r"/(\d+)$", cr)
            actual = int(m.group(1)) if m else None
            if resp.status not in (200, 206):
                return False, f"Range HTTP {resp.status}"
            if expected is not None:
                if actual is None:
                    return False, f"Range response missing total length (expected {expected})"
                if actual != expected:
                    return False, f"Content-Range mismatch: expected {expected}, got {actual}"
            return True, f"Range HTTP {resp.status} (total={actual})"
    except urllib.error.HTTPError as e:
        return False, f"Range HTTP {e.code} {e.reason}"
    except Exception as e:
        return False, str(e)


def verify_entries(
    entries: list[dict],
    release_fetcher=fetch_github_release_assets,
    head_prober=head_probe_url,
    token: str | None = None,
) -> dict:
    """Verify all entries. Groups GitHub release URLs by (owner, repo, tag) to query each tag once."""
    failures: list[str] = []
    by_tag: dict[tuple[str, str, str], list[tuple[dict, str]]] = {}
    other: list[dict] = []

    for e in entries:
        parsed = parse_github_release_url(e["url"])
        if parsed is None:
            other.append(e)
        else:
            owner, repo, tag, asset = parsed
            by_tag.setdefault((owner, repo, tag), []).append((e, asset))

    tags_checked = 0
    assets_verified = 0
    head_verified = 0

    for (owner, repo, tag), items in sorted(by_tag.items()):
        tags_checked += 1
        try:
            assets = release_fetcher(owner, repo, tag, token=token)
        except urllib.error.HTTPError as err:
            # Rate limit or transient API error: fall back to direct HEAD on each unique URL in this tag.
            seen_urls: dict[tuple[str, int | None], tuple[bool, str]] = {}
            for entry, _asset in items:
                u = entry["url"]
                key = (u, entry["expected"])
                if key not in seen_urls:
                    seen_urls[key] = head_prober(u, entry["expected"])
                ok, detail = seen_urls[key]
                if ok:
                    head_verified += 1
                else:
                    failures.append(f"{entry['context']}: {detail} ({u}) [API fallback after HTTP {err.code}]")
            continue

        if assets is None:
            failures.append(
                f"Release tag `{owner}/{repo}@{tag}` does not exist or is draft "
                f"(referenced by {len(items)} pack file(s), e.g. {items[0][0]['context']})"
            )
            continue

        for entry, asset in items:
            if asset not in assets:
                failures.append(
                    f"{entry['context']}: asset `{asset}` missing from release `{owner}/{repo}@{tag}` ({entry['url']})"
                )
                continue
            expected = entry["expected"]
            actual = assets[asset]
            if expected is not None and actual != expected:
                failures.append(
                    f"{entry['context']}: asset `{asset}` size mismatch on `{tag}`: expected {expected}, got {actual}"
                )
                continue
            assets_verified += 1

    seen_other: dict[tuple[str, int | None], tuple[bool, str]] = {}
    for entry in other:
        u = entry["url"]
        key = (u, entry["expected"])
        if key not in seen_other:
            seen_other[key] = head_prober(u, entry["expected"])
        ok, detail = seen_other[key]
        if ok:
            head_verified += 1
        else:
            failures.append(f"{entry['context']}: {detail} ({u})")

    return {
        "totalEntries": len(entries),
        "uniqueReleaseTags": tags_checked,
        "releaseAssetsVerified": assets_verified,
        "headProbesVerified": head_verified,
        "failureCount": len(failures),
        "failures": failures,
    }


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description="Verify 100% of embedded pack release tags and asset URLs.")
    ap.add_argument("--root", type=Path, default=Path.cwd(), help="Repository root")
    ap.add_argument("--json-out", type=Path, default=None, help="Optional JSON report path")
    args = ap.parse_args(argv)

    _gameplay, pack_manifests = embedded_manifests(args.root)
    entries, static_failures = collect_pack_entries(args.root, pack_manifests)
    token = os.environ.get("GITHUB_TOKEN") or os.environ.get("GH_TOKEN") or None
    result = verify_entries(entries, token=token)
    result["packManifests"] = pack_manifests
    result["failures"] = static_failures + result["failures"]
    result["failureCount"] = len(result["failures"])

    if args.json_out:
        args.json_out.write_text(json.dumps(result, indent=2), encoding="utf-8")

    print(
        f"Pack URL verification: manifests={len(pack_manifests)} entries={result['totalEntries']} "
        f"release_tags={result['uniqueReleaseTags']} assets_ok={result['releaseAssetsVerified']} "
        f"head_ok={result['headProbesVerified']} failures={result['failureCount']}"
    )
    for f in result["failures"][:40]:
        print(f"FAIL: {f}")
    return 1 if result["failureCount"] else 0


if __name__ == "__main__":
    raise SystemExit(main())
