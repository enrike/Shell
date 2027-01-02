# Signing and notarizing WireSampler on macOS

Without signing and notarization, macOS blocks the downloaded app and plugins ("cannot be opened"
or "is damaged"). Users can remove the quarantine by hand (`xattr -dr com.apple.quarantine …`, see
the README's *Install* section), but the normal route is to sign and notarize. The CI does it automatically as soon
as the secrets below exist; without them it uses an ad-hoc signature (enough for Apple Silicon to
load the binaries, but it does not remove the warning).

## What you need

1. **Apple Developer Program** membership (99 USD/year), personal or for ixi audio: https://developer.apple.com/programs/
   - A free Apple account is not enough: it cannot create *Developer ID* certificates.
2. A **"Developer ID Application" certificate** (signs apps and plugins distributed outside the App Store).
   - On a Mac: Xcode → Settings → Accounts → your team → *Manage Certificates* → `+` → *Developer ID Application*.
     (Or on developer.apple.com → Certificates, with a CSR made in *Keychain Access*.)
   - Export the certificate **with its private key** from *Keychain Access* as a `.p12` with a password.
   - A *Developer ID Installer* certificate is only needed for a `.pkg` installer.
3. Your **Team ID**: 10 characters, on developer.apple.com → Membership.
4. An **app-specific password** for notarization: https://account.apple.com → Sign-In and Security →
   *App-Specific Passwords*. `notarytool` uses it together with your Apple ID.

## GitHub secrets

Repository → Settings → Secrets and variables → Actions → *New repository secret*:

| Secret | Value |
|---|---|
| `MACOS_CERTIFICATE` | the `.p12` in base64: `base64 -i DeveloperID.p12 \| pbcopy` |
| `MACOS_CERTIFICATE_PWD` | the `.p12` password |
| `MACOS_SIGN_IDENTITY` | the exact name, e.g. `Developer ID Application: First Last (ABCDE12345)` (see `security find-identity -v -p codesigning`) |
| `APPLE_ID` | the email of your developer Apple ID |
| `APPLE_TEAM_ID` | the Team ID |
| `APPLE_APP_PASSWORD` | the app-specific password |

With the first three the CI signs. With all six it also notarizes. Secrets are not available to
pull requests from forks: those builds are signed ad hoc.

## What the CI does (`packaging/macos-sign.sh`)

1. Creates a temporary keychain and imports the certificate.
2. Signs with the hardened runtime and a timestamp (`codesign --options runtime --timestamp`):
   the LV2 binary, `WireSampler.vst3` and `WireSampler.app`.
3. Uploads all three to Apple with `xcrun notarytool submit --wait` (1 to 15 minutes).
4. Staples the ticket to `WireSampler.app` and `WireSampler.vst3` (`xcrun stapler staple`) so they work
   offline. The LV2 folder cannot be stapled: Gatekeeper checks its notarization online the first time.
5. Deletes the keychain.

WireSampler does not use the network. The SAMPLING card records the audio input: the Standalone declares
`NSMicrophoneUsageDescription` (`MICROPHONE_PERMISSION_ENABLED` in CMake), so macOS asks for microphone access.
With a Developer ID signature and the hardened runtime it will also need the
`com.apple.security.device.audio-input` entitlement (not set yet: no certificate so far).

## Checking on a Mac

```
codesign --verify --deep --strict --verbose=2 WireSampler.app
spctl --assess --type execute --verbose WireSampler.app      # expect: accepted, source=Notarized Developer ID
xcrun stapler validate WireSampler.vst3
```

## Publishing a release

```
git tag v0.1.0
git push origin v0.1.0
```

The CI builds the three platforms and creates a GitHub *Release* with
`WireSampler-v0.1.0-Linux.zip`, `WireSampler-v0.1.0-Windows.zip` and `WireSampler-v0.1.0-macOS.zip`.
(Sessions cannot push tags: the owner does it, see CLAUDE.md.)

While the macOS packages are unsigned, add this to the Release notes (check that it names WireSampler):

```
macOS: these builds are not signed or notarized yet. macOS says WireSampler "cannot be opened" or "is damaged", and
a DAW may not load the plugins. On macOS 15 (Sequoia) and later, right-click > Open is no longer enough: open
WireSampler once, then allow it with "Open Anyway" in System Settings > Privacy & Security, or remove the quarantine
in Terminal (then rescan the plugins in your DAW):

xattr -dr com.apple.quarantine /Applications/WireSampler.app
xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/VST3/WireSampler.vst3
xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/Components/WireSampler.component
xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/LV2/WireSampler.lv2
```

## Windows

The Windows binaries are not signed: SmartScreen warns the first time ("More info" →
"Run anyway"). Removing that warning needs a paid code-signing certificate (e.g. Azure Trusted
Signing, or an OV/EV certificate); it is not essential for plugins.
