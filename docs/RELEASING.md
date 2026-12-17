# Releasing Drum Insert

## What a release contains

| File | Platform | Installs to |
|---|---|---|
| `DrumInsert-<version>-Windows-x64-Setup.exe` | Windows 10/11, 64-bit | `C:\Program Files\Common Files\VST3\Drum Insert.vst3` |
| `DrumInsert-<version>-macOS.dmg`, which contains `Install Drum Insert.pkg` | macOS 11+, Apple Silicon and Intel (universal) | `/Library/Audio/Plug-Ins/VST3/Drum Insert.vst3` |

Both installers:
- show the licence (AGPLv3) and a short getting-started page;
- remove an older Drum Insert bundle first, so updates never leave stale files;
- never touch your grooves, presets, drum maps or saved instrument maps. Those are in
  `%APPDATA%\DrumInsert` (Windows) or `~/Library/Application Support/DrumInsert` (macOS).

The Windows installer includes an uninstaller (Settings > Apps > "Drum Insert"). On macOS,
uninstall by deleting the bundle, as explained in the DMG's "Read Me.txt".

## How a release is made

1. Set the version in `CMakeLists.txt` (`project(DrumInsert VERSION x.y.z …)`) and push.
2. Optional dry run: **Actions › Release installers › Run workflow**. This builds, tests,
   packages, **installs each package on a clean machine, validates the installed plugin with
   pluginval at strictness 10**, uninstalls it again (Windows), and publishes nothing.
3. Tag and push: `git tag v0.1.0 && git push origin v0.1.0`. The same workflow runs, then
   attaches both installers to a GitHub Release. Tags with a dash (`v0.2.0-beta1`) become
   pre-releases. The workflow refuses to run if the tag doesn't match the CMake version.

The release notes say where the source for that exact version is (the tag). That is what
the AGPLv3 requires.

## Signing (optional, but recommended before a public release)

Without signing, both installers work, but the operating system warns first:
- **Windows SmartScreen** shows "Windows protected your PC". Click *More info › Run anyway*.
- **macOS Gatekeeper** refuses to open the package. Go to *System Settings › Privacy & Security*
  and click *Open Anyway*. The DMG's "Read Me.txt" explains this to users.

The workflow signs automatically as soon as these repository secrets exist
(*Settings › Secrets and variables › Actions*). Each secret is only used for signing.

### macOS: Apple Developer ID and notarization

Needs a paid Apple Developer Program membership (US$99/year).

| Secret | Value |
|---|---|
| `MACOS_CERTIFICATES_P12_BASE64` | One `.p12` export containing **both** your *Developer ID Application* and *Developer ID Installer* certificates with their private keys, base64-encoded (`base64 -i certs.p12 \| pbcopy`) |
| `MACOS_CERTIFICATES_PASSWORD` | The password you set when exporting the `.p12` |
| `MACOS_SIGN_APP_IDENTITY` | `Developer ID Application: Your Name (TEAMID)` |
| `MACOS_SIGN_INSTALLER_IDENTITY` | `Developer ID Installer: Your Name (TEAMID)` |
| `APPLE_ID` | Your Apple ID email |
| `APPLE_APP_PASSWORD` | An app-specific password from appleid.apple.com |
| `APPLE_TEAM_ID` | Your 10-character Team ID |

What `packaging/macos/make_dmg.sh` then does:
1. Signs the scanner helper with the hardened runtime and `packaging/macos/scanner.entitlements`.
   It needs *disable library validation* because its job is to load other companies' plugins,
   and *JIT / unsigned executable memory* because some of those plugins require it.
2. Signs the plugin bundle (hardened runtime, secure timestamp).
3. Builds the `.pkg`, signs it with the Installer certificate, notarizes it with
   `notarytool` and staples the ticket.
4. Builds the DMG, signs it, notarizes it and staples it.

The plugin itself runs inside your DAW's process, so the DAW's own entitlements apply to it
and Drum Insert needs no entitlements of its own.

### Windows: Authenticode

| Secret | Value |
|---|---|
| `WINDOWS_PFX_BASE64` | Your code-signing certificate as a `.pfx`, base64-encoded (`[Convert]::ToBase64String([IO.File]::ReadAllBytes("cert.pfx"))`) |
| `WINDOWS_PFX_PASSWORD` | Its password |

The plugin binary, the scanner helper and the installer are signed with SHA-256 and a
timestamp. Note: since 2023, new OV/EV certificates are issued only on hardware tokens or
in cloud HSMs, so a `.pfx` file may not be available for a new certificate. The current
alternative is **Azure Trusted Signing** (about US$10/month): replace the two `signtool`
steps in `.github/workflows/release.yml` with the `azure/trusted-signing-action`. That
change can be made once you have an account.

## Building the installers locally

Windows (Inno Setup 6 installed):
```
cmake -S . -B build && cmake --build build --config Release
iscc /DAppVersion=0.1.0 "/DBundleDir=%CD%\build\DrumInsert_artefacts\Release\VST3\Drum Insert.vst3" /DOutDir=%CD%\dist packaging\windows\DrumInsert.iss
```

macOS:
```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build --config Release
packaging/macos/make_dmg.sh "build/DrumInsert_artefacts/Release/VST3/Drum Insert.vst3" 0.1.0 dist
```
