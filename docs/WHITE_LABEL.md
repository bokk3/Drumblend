# White-Label & Multi-Studio Releases

DrumBlend keeps all publisher/studio identifiers out of the source tree so the same repository can produce independently branded, co-installable builds for multiple licensed studios — without maintaining per-client forks or committing client details into the repository.

## Brand Identity Parameters

Every build takes six identity parameters (frozen per studio after the first build leaves the team, per `SPEC.md` P-6):

| Parameter / Env Var | CMake / Packaging Target | Rules & Notes |
| --- | --- | --- |
| `DB_COMPANY_NAME` | `CMakeLists.txt`, `DrumBlend.iss` | Studio / publisher display name; also determines user data folder (`<AppData>/<Company>/<Product>`). |
| `DB_PRODUCT_NAME` | `CMakeLists.txt`, `build_pkg.sh`, `DrumBlend.iss` | Plug-in & standalone display name (default: `DrumBlend`). |
| `DB_BUNDLE_ID` | `CMakeLists.txt`, `build_pkg.sh` | Reverse-DNS macOS bundle & `.pkg` ID (e.g. `com.acmestudio.drumblend`). |
| `DB_MANUFACTURER_CODE` | `CMakeLists.txt`, `auval` | 4 ASCII alphanumeric chars, at least 1 uppercase letter (e.g. `Acme`). |
| `DB_PLUGIN_CODE` | `CMakeLists.txt`, `auval` | 4 ASCII chars: 1st uppercase, remaining 3 lowercase/digits (default: `Dbld`). |
| `WIN_APP_ID` | `DrumBlend.iss` (`/DAppId=...`) | Unique GUID (without outer braces, e.g. `12345678-ABCD-...`) so two studio builds never collide in Windows Add/Remove Programs. |

Because each studio gets its own `DB_BUNDLE_ID`, `DB_MANUFACTURER_CODE`, `DB_COMPANY_NAME`, and `WIN_APP_ID`, builds for different studios can coexist side by side on the same DAW machine without overwriting each other's plug-ins, installers, presets, or settings.

## Local Branded Build

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DDB_COMPANY_NAME="Acme Studio" \
  -DDB_PRODUCT_NAME="AcmeDrums" \
  -DDB_BUNDLE_ID="com.acmestudio.acmedrums" \
  -DDB_MANUFACTURER_CODE="Acme" \
  -DDB_PLUGIN_CODE="Adrm"
cmake --build build --config Release
```

Invalid 4-character codes fail immediately at CMake configure time.

## Onboarding a New Studio in GitHub Actions

1. Open **Settings -> Environments -> New environment** in GitHub and create an environment for the studio (e.g. `studio-acme`).
2. Under **Environment variables**, set:
   - `DB_COMPANY_NAME`
   - `DB_BUNDLE_ID`
   - `DB_MANUFACTURER_CODE`
   - `WIN_APP_ID` (generate a fresh GUID, e.g. `[guid]::NewGuid().ToString().ToUpper()` in PowerShell or `uuidgen` on macOS/Linux)
   - Optional: `DB_PRODUCT_NAME` (defaults to `DrumBlend`), `DB_PLUGIN_CODE` (defaults to `Dbld`)
3. Under **Environment secrets**, configure signing credentials (any secret omitted here automatically inherits from repository-level secrets, so you can either sign with your own developer certificates or override per studio with the studio's own certificates):
   - **macOS (Developer ID + Apple Notary):**
     - `APPLE_APP_CERT`
     - `APPLE_APP_CERT_P12_BASE64`
     - `APPLE_APP_CERT_PASSWORD`
     - `APPLE_INSTALLER_CERT`
     - `APPLE_INSTALLER_CERT_P12_BASE64`
     - `APPLE_INSTALLER_CERT_PASSWORD`
     - `APPLE_NOTARY_KEY_BASE64`
     - `APPLE_NOTARY_KEY_ID`
     - `APPLE_NOTARY_ISSUER`
   - **Windows (Authenticode PFX):**
     - `WIN_CERT_PFX_BASE64` (base64-encoded `.pfx` certificate)
     - `WIN_CERT_PASSWORD`

## Triggering a Signed Studio Release

1. Go to **Actions -> `studio-release` -> Run workflow**.
2. Fill in:
   - **`studio_environment`**: e.g. `studio-acme`
   - **`version`**: e.g. `0.2.0-acme.1`
   - **`require_macos_signing`**: `true` (fails if macOS signing/notarisation secrets are missing)
   - **`require_windows_signing`**: `true` once Windows signing credentials are configured (`false` allows unsigned Windows installers in the meantime)
3. When the run succeeds, download `<studio_environment>-<version>-bundle` from the workflow run's **Artifacts** section. It contains the `.pkg`, `.exe`, and `SHA256SUMS.txt` and is never published to public GitHub Releases.
