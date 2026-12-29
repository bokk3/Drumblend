#!/usr/bin/env bash
# DrumBlend macOS Universal .pkg installer builder (SPEC §16.5, §16.6, INS-01, INS-02).
# Compatible with macOS bash 3.2.
#
# Usage:
#   packaging/macos/build_pkg.sh <version> [build_dir] [output_dir]
#
# Optional white-label identity overrides (passed via CI environment/variables):
#   PRODUCT_NAME          Display & bundle name of the plug-in/app (default: DrumBlend)
#   BUNDLE_ID             Reverse-DNS bundle identifier (default: com.clientcompany.drumblend)
#   TARGET_NAME           CMake target name for artefacts directory (default: DrumBlend)
#
# Optional signing & notarisation environment variables (never committed; passed via CI secrets):
#   APPLE_APP_CERT        Developer ID Application certificate identity (signs .vst3, .component, .app, CLI)
#   APPLE_INSTALLER_CERT  Developer ID Installer certificate identity (signs final .pkg)
#   APPLE_NOTARY_KEY      Path to App Store Connect API .p8 key file
#   APPLE_NOTARY_KEY_ID   App Store Connect API Key ID
#   APPLE_NOTARY_ISSUER   App Store Connect API Issuer UUID

set -euo pipefail

VERSION="${1:-0.1.0}"
# Apple pkgbuild requires a dotted numeric version (e.g. 0.2.0), while filenames/titles may include prerelease suffixes.
PKG_VERSION="${VERSION%%-*}"
BUILD_DIR="${2:-build}"
OUT_DIR="${3:-dist}"
TARGET_NAME="${TARGET_NAME:-DrumBlend}"
PRODUCT_NAME="${PRODUCT_NAME:-DrumBlend}"
BUNDLE_ID="${BUNDLE_ID:-com.clientcompany.drumblend}"

ARTEFACTS="${BUILD_DIR}/${TARGET_NAME}_artefacts/Release"
CLI_BIN="${BUILD_DIR}/drumblend-import_artefacts/Release/drumblend-import"

echo "Packaging macOS installer: product='${PRODUCT_NAME}' bundle_id='${BUNDLE_ID}' version='${VERSION}'"

WORK_DIR="$(mktemp -d)"
trap 'rm -rf "${WORK_DIR}"' EXIT

mkdir -p "${OUT_DIR}"

sign_binary() {
  local target="$1"
  if [[ -n "${APPLE_APP_CERT:-}" ]]; then
    echo "Signing ${target}..."
    if [[ -n "${APPLE_KEYCHAIN:-}" ]]; then
      codesign --force --deep --options runtime --timestamp --keychain "${APPLE_KEYCHAIN}" --sign "${APPLE_APP_CERT}" "${target}"
    else
      codesign --force --deep --options runtime --timestamp --sign "${APPLE_APP_CERT}" "${target}"
    fi
    codesign --verify --deep --strict --verbose=2 "${target}"
  fi
}

# Stage AU, VST3, Standalone, and CLI into separate component roots (SPEC §16.6, INS-01: no samples).
AU_ROOT="${WORK_DIR}/au_root"
VST3_ROOT="${WORK_DIR}/vst3_root"
APP_ROOT="${WORK_DIR}/app_root"
CLI_ROOT="${WORK_DIR}/cli_root"

mkdir -p "${AU_ROOT}/Library/Audio/Plug-Ins/Components"
mkdir -p "${VST3_ROOT}/Library/Audio/Plug-Ins/VST3"
mkdir -p "${APP_ROOT}/Applications"
mkdir -p "${CLI_ROOT}/usr/local/bin"

cp -R "${ARTEFACTS}/AU/${PRODUCT_NAME}.component" "${AU_ROOT}/Library/Audio/Plug-Ins/Components/"
cp -R "${ARTEFACTS}/VST3/${PRODUCT_NAME}.vst3" "${VST3_ROOT}/Library/Audio/Plug-Ins/VST3/"
cp -R "${ARTEFACTS}/Standalone/${PRODUCT_NAME}.app" "${APP_ROOT}/Applications/"
cp "${CLI_BIN}" "${CLI_ROOT}/usr/local/bin/drumblend-import"
chmod +x "${CLI_ROOT}/usr/local/bin/drumblend-import"

# Embed third-party notices and changelog in the app bundle's Resources if present.
if [[ -f "THIRD_PARTY_NOTICES.md" ]]; then
  cp "THIRD_PARTY_NOTICES.md" "${APP_ROOT}/Applications/${PRODUCT_NAME}.app/Contents/Resources/"
fi
if [[ -f "CHANGELOG.md" ]]; then
  cp "CHANGELOG.md" "${APP_ROOT}/Applications/${PRODUCT_NAME}.app/Contents/Resources/"
fi

sign_binary "${AU_ROOT}/Library/Audio/Plug-Ins/Components/${PRODUCT_NAME}.component"
sign_binary "${VST3_ROOT}/Library/Audio/Plug-Ins/VST3/${PRODUCT_NAME}.vst3"
sign_binary "${APP_ROOT}/Applications/${PRODUCT_NAME}.app"
sign_binary "${CLI_ROOT}/usr/local/bin/drumblend-import"

pkgbuild --root "${AU_ROOT}" \
  --identifier "${BUNDLE_ID}.au" \
  --version "${PKG_VERSION}" \
  --install-location "/" \
  "${WORK_DIR}/au.pkg"

pkgbuild --root "${VST3_ROOT}" \
  --identifier "${BUNDLE_ID}.vst3" \
  --version "${PKG_VERSION}" \
  --install-location "/" \
  "${WORK_DIR}/vst3.pkg"

pkgbuild --root "${APP_ROOT}" \
  --identifier "${BUNDLE_ID}.standalone" \
  --version "${PKG_VERSION}" \
  --install-location "/" \
  "${WORK_DIR}/standalone.pkg"

pkgbuild --root "${CLI_ROOT}" \
  --identifier "${BUNDLE_ID}.cli" \
  --version "${PKG_VERSION}" \
  --install-location "/" \
  "${WORK_DIR}/cli.pkg"

cat > "${WORK_DIR}/Distribution.xml" <<EOF
<?xml version="1.0" encoding="utf-8"?>
<installer-gui-script minSpecVersion="2">
  <title>${PRODUCT_NAME} ${VERSION}</title>
  <options customize="always" require-scripts="false" hostArchitectures="arm64,x86_64"/>
  <choices-outline>
    <line choice="au"/>
    <line choice="vst3"/>
    <line choice="standalone"/>
    <line choice="cli"/>
  </choices-outline>
  <choice id="au" title="Audio Unit (AU v2 — Logic Pro)" selected="true">
    <pkg-ref id="${BUNDLE_ID}.au"/>
  </choice>
  <choice id="vst3" title="VST3 Plug-in" selected="true">
    <pkg-ref id="${BUNDLE_ID}.vst3"/>
  </choice>
  <choice id="standalone" title="Standalone Application" selected="true">
    <pkg-ref id="${BUNDLE_ID}.standalone"/>
  </choice>
  <choice id="cli" title="Command-line Importer (drumblend-import)" selected="true">
    <pkg-ref id="${BUNDLE_ID}.cli"/>
  </choice>
  <pkg-ref id="${BUNDLE_ID}.au" version="${PKG_VERSION}">au.pkg</pkg-ref>
  <pkg-ref id="${BUNDLE_ID}.vst3" version="${PKG_VERSION}">vst3.pkg</pkg-ref>
  <pkg-ref id="${BUNDLE_ID}.standalone" version="${PKG_VERSION}">standalone.pkg</pkg-ref>
  <pkg-ref id="${BUNDLE_ID}.cli" version="${PKG_VERSION}">cli.pkg</pkg-ref>
</installer-gui-script>
EOF

UNSIGNED_PKG="${WORK_DIR}/${PRODUCT_NAME}-${VERSION}-macOS-unsigned.pkg"
FINAL_PKG="${OUT_DIR}/${PRODUCT_NAME}-${VERSION}-macOS.pkg"

productbuild --distribution "${WORK_DIR}/Distribution.xml" \
  --package-path "${WORK_DIR}" \
  "${UNSIGNED_PKG}"

if [[ -n "${APPLE_INSTALLER_CERT:-}" ]]; then
  echo "Signing installer package..."
  if [[ -n "${APPLE_KEYCHAIN:-}" ]]; then
    productsign --timestamp --keychain "${APPLE_KEYCHAIN}" --sign "${APPLE_INSTALLER_CERT}" "${UNSIGNED_PKG}" "${FINAL_PKG}"
  else
    productsign --timestamp --sign "${APPLE_INSTALLER_CERT}" "${UNSIGNED_PKG}" "${FINAL_PKG}"
  fi
  pkgutil --check-signature "${FINAL_PKG}"
else
  cp "${UNSIGNED_PKG}" "${FINAL_PKG}"
fi

if [[ -n "${APPLE_NOTARY_KEY:-}" && -n "${APPLE_NOTARY_KEY_ID:-}" && -n "${APPLE_NOTARY_ISSUER:-}" ]]; then
  echo "Submitting ${FINAL_PKG} for Apple notarisation..."
  xcrun notarytool submit "${FINAL_PKG}" \
    --key "${APPLE_NOTARY_KEY}" \
    --key-id "${APPLE_NOTARY_KEY_ID}" \
    --issuer "${APPLE_NOTARY_ISSUER}" \
    --wait
  xcrun stapler staple "${FINAL_PKG}"
  xcrun stapler validate "${FINAL_PKG}"
fi

echo "Built ${FINAL_PKG}"
