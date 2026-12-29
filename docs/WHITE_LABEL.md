# White-Label & Multi-Studio Releases

DrumBlend keeps all publisher/studio identifiers out of the source tree so the same repository can produce independently branded, co-installable, cryptographically signed builds for multiple licensed studios — without maintaining per-client forks or committing client details into the repository.

## Brand Identity Parameters

Every build takes six identity parameters (frozen per studio after the first build leaves the team, per `SPEC.md` P-6):

| Parameter / Env Var | CMake / Packaging Target | Rules & Notes |
| --- | --- | --- |
| `DB_COMPANY_NAME` | `CMakeLists.txt`, `DrumBlend.iss` | Studio / publisher display name; also determines user data folder (`<AppData>/<Company>/<Product>`). |
| `DB_PRODUCT_NAME` | `CMakeLists.txt`, `build_pkg.sh`, `DrumBlend.iss` | Plug-in & standalone display name (default: `DrumBlend`). Use a distinct name per studio if two builds will be installed on the same DAW machine. |
| `DB_BUNDLE_ID` | `CMakeLists.txt`, `build_pkg.sh` | Reverse-DNS macOS bundle & `.pkg` ID (e.g. `com.acmestudio.acmedrums`). |
| `DB_MANUFACTURER_CODE` | `CMakeLists.txt`, `auval` | 4 ASCII alphanumeric chars, at least 1 uppercase letter (e.g. `Acme`). |
| `DB_PLUGIN_CODE` | `CMakeLists.txt`, `auval` | 4 ASCII chars: 1st uppercase, remaining 3 lowercase/digits (default: `Dbld`). |
| `WIN_APP_ID` | `DrumBlend.iss` (`/DAppId=...`) | Unique GUID (without outer braces, e.g. `12345678-ABCD-...`) so two studio builds never collide in Windows Add/Remove Programs. |

## Quick Studio Onboarding (`packaging/onboard_studio.py`)

Use the zero-dependency onboarding CLI to validate parameters, generate a fresh `WIN_APP_ID`, and provision the GitHub Environment (`studio-<slug>`) without ever committing studio data to the repo:

```bash
# Preview commands and optionally save a private local JSON record (do not commit!)
python3 packaging/onboard_studio.py onboard \
  --slug acme \
  --company "Acme Studio" \
  --product "AcmeDrums" \
  --bundle-id "com.acmestudio.acmedrums" \
  --manufacturer-code Acme \
  --plugin-code Adrm \
  --write-json ../private-studios/acme.json

# Apply directly to GitHub via gh CLI
python3 packaging/onboard_studio.py onboard \
  --slug acme \
  --company "Acme Studio" \
  --product "AcmeDrums" \
  --bundle-id "com.acmestudio.acmedrums" \
  --manufacturer-code Acme \
  --plugin-code Adrm \
  --apply
```

### Multi-Studio Co-Installation Collision Check

Before onboarding a new studio, check all private studio JSON profiles for ID or install-path collisions:

```bash
python3 packaging/onboard_studio.py check-coinstall ../private-studios/*.json
```

This verifies uniqueness of `DB_BUNDLE_ID`, `(DB_MANUFACTURER_CODE, DB_PLUGIN_CODE)`, `WIN_APP_ID`, Windows `<Company>/<Product>` directories, and warns if two studios share the exact same `.vst3`/`.component` filename.

## Code Signing & Verification

Both `.github/workflows/build.yml` and `.github/workflows/studio-release.yml` automatically verify every signature after signing:

### macOS (Developer ID + Apple Notary)
Configure these secrets at the repository level (shared across studios) or override them per GitHub Environment:
- `APPLE_APP_CERT`, `APPLE_APP_CERT_P12_BASE64`, `APPLE_APP_CERT_PASSWORD`
- `APPLE_INSTALLER_CERT`, `APPLE_INSTALLER_CERT_P12_BASE64`, `APPLE_INSTALLER_CERT_PASSWORD`
- `APPLE_NOTARY_KEY_BASE64`, `APPLE_NOTARY_KEY_ID`, `APPLE_NOTARY_ISSUER`

`packaging/macos/build_pkg.sh` enforces `codesign --verify --deep --strict`, `pkgutil --check-signature`, and `xcrun stapler validate`.

### Windows (Option A: Azure Trusted Signing — Recommended)
Azure Trusted Signing (Microsoft Artifact Signing) provides immediate SmartScreen reputation without a hardware USB token. Set these secrets at repository or environment scope:
- `AZURE_TENANT_ID`
- `AZURE_CLIENT_ID`
- `AZURE_CLIENT_SECRET`
- `AZURE_TRUSTED_SIGNING_ENDPOINT` (e.g. `https://eus.codesigning.azure.net/`)
- `AZURE_TRUSTED_SIGNING_ACCOUNT`
- `AZURE_TRUSTED_SIGNING_PROFILE`

### Windows (Option B: PFX Authenticode Certificate)
If using a traditional `.pfx` certificate (OV/EV), set:
- `WIN_CERT_PFX_BASE64` (base64-encoded `.pfx`)
- `WIN_CERT_PASSWORD`

`packaging/windows/sign_windows.ps1` signs the `.vst3`, Standalone `.exe`, `drumblend-import.exe`, and Inno Setup installer with SHA-256 + RFC 3161 DigiCert timestamp, runs `signtool verify /pa`, and always removes temporary `.pfx` files in a `finally` block.

## Triggering a Signed Studio Release

1. Go to **Actions -> `studio-release` -> Run workflow**.
2. Fill in:
   - **`studio_environment`**: e.g. `studio-acme`
   - **`version`**: e.g. `0.3.0-acme.1`
   - **`require_macos_signing`**: `true`
   - **`require_windows_signing`**: `true` once Azure Trusted Signing or PFX secrets are provisioned
3. Download `<studio_environment>-<version>-bundle` from the workflow run's **Artifacts** section (contains `.pkg`, `.exe`, and `SHA256SUMS.txt`; never published to public GitHub Releases).
