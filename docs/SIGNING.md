# Code signing and notarisation

## macOS (prepared, needs an Apple Developer ID)

The CI ad-hoc signs the universal binary (`codesign --sign -`). That lets it
run on Apple silicon, but Gatekeeper still blocks a downloaded copy until the
user clears the download flag (README, "macOS says the detector cannot be
opened"). To remove that step, sign with a Developer ID and notarise:

Needs (owner step): an Apple Developer Program membership ($99/year) for the
company, a "Developer ID Application" certificate, and an app-specific
password or App Store Connect API key for `notarytool`.

Store them in the vault (`credctl`), then add these GitHub Actions secrets to
sightradar-hq/lightroom-face-blur: `MACOS_CERT_P12` (base64), `MACOS_CERT_PASSWORD`,
`NOTARY_KEY_ID`, `NOTARY_ISSUER_ID`, `NOTARY_KEY_P8` (base64).

Steps to add to the macOS job after `lipo`:

```sh
# import the certificate into a temporary keychain
security create-keychain -p "$RUNNER_TEMP_PW" build.keychain
security import cert.p12 -k build.keychain -P "$MACOS_CERT_PASSWORD" -T /usr/bin/codesign
security set-key-partition-list -S apple-tool:,apple: -s -k "$RUNNER_TEMP_PW" build.keychain
security list-keychains -s build.keychain
# sign with hardened runtime + secure timestamp
codesign --force --options runtime --timestamp \
  --sign "Developer ID Application: <Company> (<TEAMID>)" dist/mac/faceblur
# notarise (a bare binary must be zipped for submission; it cannot be stapled,
# Gatekeeper checks the ticket online)
ditto -c -k dist/mac/faceblur faceblur.zip
xcrun notarytool submit faceblur.zip --key key.p8 --key-id "$NOTARY_KEY_ID" --issuer "$NOTARY_ISSUER_ID" --wait
```

## Windows (optional)

Unsigned `faceblur.exe` runs when Lightroom starts it (SmartScreen checks
files opened from Explorer, not child processes), but some antivirus tools
flag new unsigned binaries. An OV/EV code-signing certificate or a cloud code-signing service
(owner step) would let CI sign it with `signtool sign /fd
SHA256 /tr <timestamp-url> /td SHA256`.
