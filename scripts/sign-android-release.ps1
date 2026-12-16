# Signs the last Android build with the project owner's release key, for builds people download.
# Run it yourself: apksigner asks for the key's password, so it is never stored in a file or script.
#   powershell -ExecutionPolicy Bypass -File scripts\sign-android-release.ps1
# Make the key once (keytool asks for a new password; keep it and the .jks file backed up, because
# Android only installs updates signed with the same key):
#   & "C:\Program Files\Android\Android Studio\jbr\bin\keytool.exe" -genkeypair -keystore E:\AI1Emu-android\keys\ai1emu-release.jks -alias ai1emu -keyalg RSA -keysize 4096 -validity 10000 -dname "CN=AI1 Emu"
# Never commit the .jks file. Builds made by scripts/build-android.sh stay signed with the local
# test key, which is fine for testing but must not be published.
param(
 [string]$Keystore = 'E:\AI1Emu-android\keys\ai1emu-release.jks',
 [string]$Work = 'E:\AI1Emu-android'
)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$version = (Select-String -Path (Join-Path $root 'source\app_version.h') -Pattern 'AI1EMU_VERSION "([^"]+)"').Matches[0].Groups[1].Value
$aligned = Join-Path $Work 'build\aligned.apk'
$sdk = Join-Path $env:LOCALAPPDATA 'Android\Sdk\build-tools\36.0.0'
$out = Join-Path $root "build\android\AI1-Emu-v$version-Android.apk"
if (-not (Test-Path $Keystore)) { throw "No release key at $Keystore. Make it first with the keytool command at the top of this script." }
if (-not (Test-Path $aligned)) { throw "No Android build found at $aligned. Run scripts/build-android.sh first." }
$env:JAVA_HOME = 'C:\Program Files\Android\Android Studio\jbr'
& (Join-Path $sdk 'apksigner.bat') sign --ks $Keystore --ks-key-alias ai1emu --out $out $aligned
if ($LASTEXITCODE) { throw 'Signing failed.' }
& (Join-Path $sdk 'apksigner.bat') verify --print-certs $out
Write-Host "`nRelease APK: $out"
Write-Host "SHA-256: $((Get-FileHash $out -Algorithm SHA256).Hash.ToLower())"
