#!/usr/bin/env python3
"""White-label studio onboarding, validation, and co-installation collision checker for DrumBlend.

Zero external dependencies (Python 3.9+ stdlib only).

Examples:
    # Validate a studio's brand identity parameters (used in CI pre-flight)
    python3 packaging/onboard_studio.py validate \
        --company "Acme Studio" --product "AcmeDrums" \
        --bundle-id "com.acmestudio.acmedrums" \
        --manufacturer-code Acme --plugin-code Adrm \
        --win-app-id 12345678-1234-4123-8123-1234567890AB

    # Generate a fresh studio config + print GitHub Environment setup commands
    python3 packaging/onboard_studio.py onboard \
        --slug acme --company "Acme Studio" --product "AcmeDrums" \
        --bundle-id "com.acmestudio.acmedrums" \
        --manufacturer-code Acme --plugin-code Adrm

    # Check two or more studio JSON profiles for co-installation collisions
    python3 packaging/onboard_studio.py check-coinstall studio-a.json studio-b.json
"""

from __future__ import annotations

import argparse
import json
import re
import shlex
import subprocess
import sys
import uuid
from dataclasses import asdict, dataclass
from pathlib import Path

MFR_RE = re.compile(r"^[A-Za-z0-9]{4}$")
PLG_RE = re.compile(r"^[A-Z][a-z0-9]{3}$")
BUNDLE_RE = re.compile(r"^[A-Za-z0-9-]+(\.[A-Za-z0-9-]+){2,}$")
GUID_RE = re.compile(r"^[0-9A-Fa-f]{8}-[0-9A-Fa-f]{4}-[0-9A-Fa-f]{4}-[0-9A-Fa-f]{4}-[0-9A-Fa-f]{12}$")
SLUG_RE = re.compile(r"^[a-z0-9][a-z0-9-]{1,30}$")

PLACEHOLDER_COMPANY = "clientcompany"
PLACEHOLDER_BUNDLE = "com.clientcompany.drumblend"
PLACEHOLDER_APP_ID = "8D6B4F3E-4C12-4A9E-9A51-5B9C3E1E7F01"


@dataclass
class StudioProfile:
    slug: str
    company_name: str
    product_name: str
    bundle_id: str
    manufacturer_code: str
    plugin_code: str
    win_app_id: str


def normalize_guid(raw: str) -> str:
    return raw.strip().strip("{}").upper()


def validate_profile(profile: StudioProfile, *, allow_placeholders: bool = False) -> tuple[list[str], list[str]]:
    errors: list[str] = []
    warnings: list[str] = []

    if not profile.company_name.strip():
        errors.append("DB_COMPANY_NAME must not be empty.")
    if not profile.product_name.strip():
        errors.append("DB_PRODUCT_NAME must not be empty.")
    if any(ch in profile.product_name for ch in r'\/:*?"<>|'):
        errors.append(f"DB_PRODUCT_NAME contains invalid filename characters: {profile.product_name!r}")
    if any(ch in profile.company_name for ch in r'\/:*?"<>|'):
        errors.append(f"DB_COMPANY_NAME contains invalid path characters: {profile.company_name!r}")

    if not BUNDLE_RE.match(profile.bundle_id):
        errors.append(
            f"DB_BUNDLE_ID must be a reverse-DNS identifier with at least 3 segments (got {profile.bundle_id!r})."
        )

    if not MFR_RE.match(profile.manufacturer_code) or not any(c.isupper() for c in profile.manufacturer_code):
        errors.append(
            f"DB_MANUFACTURER_CODE must be 4 ASCII alphanumeric chars with at least one uppercase letter "
            f"(got {profile.manufacturer_code!r})."
        )

    if not PLG_RE.match(profile.plugin_code):
        errors.append(
            f"DB_PLUGIN_CODE must be 4 ASCII chars starting with uppercase followed by lowercase/digits "
            f"(got {profile.plugin_code!r})."
        )

    guid = normalize_guid(profile.win_app_id)
    if not GUID_RE.match(guid):
        errors.append(f"WIN_APP_ID must be a valid UUID/GUID (got {profile.win_app_id!r}).")

    if not allow_placeholders:
        if profile.company_name.strip().lower() == PLACEHOLDER_COMPANY:
            errors.append("DB_COMPANY_NAME still uses the 'ClientCompany' placeholder.")
        if profile.bundle_id.strip().lower() == PLACEHOLDER_BUNDLE:
            errors.append("DB_BUNDLE_ID still uses the 'com.clientcompany.drumblend' placeholder.")
        if guid == PLACEHOLDER_APP_ID:
            errors.append("WIN_APP_ID still uses the default template GUID; generate a unique GUID per studio.")
        if profile.manufacturer_code == "Ccmp":
            warnings.append("DB_MANUFACTURER_CODE is still 'Ccmp' (default placeholder).")

    return errors, warnings


def check_coinstall(profiles: list[StudioProfile]) -> tuple[list[str], list[str]]:
    """Verify multiple licensed studio profiles can coexist on the same macOS & Windows DAW machine."""
    errors: list[str] = []
    warnings: list[str] = []

    seen_bundles: dict[str, str] = {}
    seen_au_ids: dict[tuple[str, str], str] = {}
    seen_app_ids: dict[str, str] = {}
    seen_win_dirs: dict[tuple[str, str], str] = {}
    seen_products: dict[str, str] = {}

    for p in profiles:
        label = p.slug or p.company_name
        p_errors, p_warnings = validate_profile(p, allow_placeholders=True)
        for e in p_errors:
            errors.append(f"[{label}] {e}")
        for w in p_warnings:
            warnings.append(f"[{label}] {w}")

        b_key = p.bundle_id.lower()
        if b_key in seen_bundles:
            errors.append(f"Bundle ID collision ({p.bundle_id}): '{seen_bundles[b_key]}' and '{label}'")
        else:
            seen_bundles[b_key] = label

        au_key = (p.manufacturer_code, p.plugin_code)
        if au_key in seen_au_ids:
            errors.append(
                f"AU/VST3 4-char ID collision ({p.manufacturer_code}/{p.plugin_code}): "
                f"'{seen_au_ids[au_key]}' and '{label}'"
            )
        else:
            seen_au_ids[au_key] = label

        guid = normalize_guid(p.win_app_id)
        if guid in seen_app_ids:
            errors.append(f"Windows Inno Setup AppId collision ({guid}): '{seen_app_ids[guid]}' and '{label}'")
        else:
            seen_app_ids[guid] = label

        win_dir = (p.company_name.lower(), p.product_name.lower())
        if win_dir in seen_win_dirs:
            errors.append(
                f"Windows install/AppData directory collision ({p.company_name}/{p.product_name}): "
                f"'{seen_win_dirs[win_dir]}' and '{label}'"
            )
        else:
            seen_win_dirs[win_dir] = label

        prod_key = p.product_name.lower()
        if prod_key in seen_products:
            warnings.append(
                f"Shared product bundle filename '{p.product_name}.vst3/.component' between "
                f"'{seen_products[prod_key]}' and '{label}': installing both on the same machine will "
                f"overwrite /Library/Audio/Plug-Ins/*/{p.product_name}.* unless DB_PRODUCT_NAME differs."
            )
        else:
            seen_products[prod_key] = label

    return errors, warnings


def cmd_validate(args: argparse.Namespace) -> int:
    profile = StudioProfile(
        slug=args.slug or "studio",
        company_name=args.company,
        product_name=args.product,
        bundle_id=args.bundle_id,
        manufacturer_code=args.manufacturer_code,
        plugin_code=args.plugin_code,
        win_app_id=args.win_app_id,
    )
    errors, warnings = validate_profile(profile, allow_placeholders=args.allow_placeholders)
    for w in warnings:
        print(f"WARNING: {w}", file=sys.stderr)
    if errors:
        for e in errors:
            print(f"ERROR: {e}", file=sys.stderr)
        return 1
    print(
        f"Studio profile OK: company={profile.company_name!r} product={profile.product_name!r} "
        f"bundle_id={profile.bundle_id!r} codes={profile.manufacturer_code}/{profile.plugin_code} "
        f"win_app_id={normalize_guid(profile.win_app_id)}"
    )
    return 0


def cmd_onboard(args: argparse.Namespace) -> int:
    if not SLUG_RE.match(args.slug):
        print(f"ERROR: --slug must match {SLUG_RE.pattern} (got {args.slug!r})", file=sys.stderr)
        return 1

    env_name = f"studio-{args.slug}" if not args.slug.startswith("studio-") else args.slug
    guid = normalize_guid(args.win_app_id) if args.win_app_id else str(uuid.uuid4()).upper()
    profile = StudioProfile(
        slug=env_name,
        company_name=args.company,
        product_name=args.product,
        bundle_id=args.bundle_id,
        manufacturer_code=args.manufacturer_code,
        plugin_code=args.plugin_code,
        win_app_id=guid,
    )
    errors, warnings = validate_profile(profile, allow_placeholders=False)
    for w in warnings:
        print(f"WARNING: {w}", file=sys.stderr)
    if errors:
        for e in errors:
            print(f"ERROR: {e}", file=sys.stderr)
        return 1

    variables = {
        "DB_COMPANY_NAME": profile.company_name,
        "DB_PRODUCT_NAME": profile.product_name,
        "DB_BUNDLE_ID": profile.bundle_id,
        "DB_MANUFACTURER_CODE": profile.manufacturer_code,
        "DB_PLUGIN_CODE": profile.plugin_code,
        "WIN_APP_ID": profile.win_app_id,
    }

    if args.write_json:
        Path(args.write_json).write_text(json.dumps(asdict(profile), indent=2) + "\n", encoding="utf-8")
        print(f"Wrote studio profile JSON (keep private, do not commit to public repo): {args.write_json}")

    commands: list[list[str]] = [
        ["gh", "api", "-X", "PUT", f"repos/{args.repo}/environments/{env_name}"],
    ]
    for k, v in variables.items():
        commands.append(["gh", "variable", "set", k, "--repo", args.repo, "--env", env_name, "--body", v])

    if args.apply:
        for cmd in commands:
            print("+", " ".join(shlex.quote(c) for c in cmd))
            subprocess.run(cmd, check=True)
        print(f"\nCreated/updated GitHub Environment '{env_name}' on {args.repo}.")
        print("Next: trigger Actions -> studio-release with studio_environment=" + env_name)
    else:
        print(f"# Commands to provision GitHub Environment '{env_name}' on {args.repo}:")
        for cmd in commands:
            print(" ".join(shlex.quote(c) for c in cmd))
        print("\n# Re-run with --apply to execute these commands directly via gh.")
    return 0


def cmd_check_coinstall(args: argparse.Namespace) -> int:
    profiles: list[StudioProfile] = []
    for path_str in args.files:
        raw = json.loads(Path(path_str).read_text(encoding="utf-8"))
        profiles.append(
            StudioProfile(
                slug=raw.get("slug", Path(path_str).stem),
                company_name=raw["company_name"],
                product_name=raw.get("product_name", "DrumBlend"),
                bundle_id=raw["bundle_id"],
                manufacturer_code=raw["manufacturer_code"],
                plugin_code=raw.get("plugin_code", "Dbld"),
                win_app_id=raw["win_app_id"],
            )
        )
    errors, warnings = check_coinstall(profiles)
    for w in warnings:
        print(f"WARNING: {w}", file=sys.stderr)
    if errors:
        for e in errors:
            print(f"ERROR: {e}", file=sys.stderr)
        return 1
    print(f"Co-installation check passed for {len(profiles)} studio profiles (0 collisions).")
    return 0


def main() -> int:
    parser = argparse.ArgumentParser(description="DrumBlend white-label studio onboarding & validation CLI")
    sub = parser.add_subparsers(dest="command", required=True)

    p_val = sub.add_parser("validate", help="Validate studio identity variables")
    p_val.add_argument("--slug", default="")
    p_val.add_argument("--company", required=True)
    p_val.add_argument("--product", default="DrumBlend")
    p_val.add_argument("--bundle-id", required=True)
    p_val.add_argument("--manufacturer-code", required=True)
    p_val.add_argument("--plugin-code", default="Dbld")
    p_val.add_argument("--win-app-id", required=True)
    p_val.add_argument("--allow-placeholders", action="store_true")
    p_val.set_defaults(func=cmd_validate)

    p_onb = sub.add_parser("onboard", help="Generate/apply a GitHub Environment for a new licensed studio")
    p_onb.add_argument("--repo", default="bokk3/Drumblend")
    p_onb.add_argument("--slug", required=True, help="Short lowercase studio slug (e.g. acme -> studio-acme)")
    p_onb.add_argument("--company", required=True)
    p_onb.add_argument("--product", default="DrumBlend")
    p_onb.add_argument("--bundle-id", required=True)
    p_onb.add_argument("--manufacturer-code", required=True)
    p_onb.add_argument("--plugin-code", default="Dbld")
    p_onb.add_argument("--win-app-id", default="", help="Optional existing GUID; omit to generate a fresh UUIDv4")
    p_onb.add_argument("--write-json", default="", help="Optional private JSON path for co-install tracking")
    p_onb.add_argument("--apply", action="store_true", help="Execute gh commands to create/update the environment")
    p_onb.set_defaults(func=cmd_onboard)

    p_co = sub.add_parser("check-coinstall", help="Verify multiple studio JSON profiles have zero ID/path collisions")
    p_co.add_argument("files", nargs="+", help="Paths to private studio JSON files")
    p_co.set_defaults(func=cmd_check_coinstall)

    args = parser.parse_args()
    return args.func(args)


if __name__ == "__main__":
    raise SystemExit(main())
