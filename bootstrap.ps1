# Builds vsebuild, the engine's build tool, with one compiler command and no other build tool (Windows).
#
#   .\bootstrap.ps1 [-Out <file>]
#
# Run from a plain PowerShell, never a Developer Command Prompt: like cmake/toolchains/windows-common.cmake, it finds MSVC
# with vswhere and the Windows SDK in the registry, and passes their include and library directories to cl as flags
# (/external:I with /external:W0, /LIBPATH:), never through INCLUDE or LIB. ENGINE_VS_INSTALL_DIR, ENGINE_WINDOWS_SDK_DIR
# and ENGINE_WINDOWS_SDK_VERSION override what it finds. The output is build\bootstrap\vsebuild.exe, compiled from
# tools\vsebuild\bootstrap.cpp with the options of the engine's own code (C++20, no exceptions, no RTTI, /W4 /WX), and
# the engine's manifest (UTF-8 code page) embedded with mt.exe.
param([string]$Out = "")

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $MyInvocation.MyCommand.Path
if ($Out -eq "") { $Out = Join-Path $root "build\bootstrap\vsebuild.exe" }

# One line on stderr and exit 2. (Write-Error under ErrorActionPreference Stop would end the script itself, with exit 1.)
function Fail([string]$message) {
    [Console]::Error.WriteLine("bootstrap.ps1: $message")
    exit 2
}

function Override([string]$name) {
    $value = [Environment]::GetEnvironmentVariable($name)
    if ($null -ne $value -and $value -ne "") { return $value.TrimEnd('\', '/') }
    return ""
}

# Visual Studio and MSVC.
$vs = Override "ENGINE_VS_INSTALL_DIR"
if ($vs -eq "") {
    $pf86 = ${env:ProgramFiles(x86)}
    if (-not $pf86) { $pf86 = "C:\Program Files (x86)" }
    $vswhere = Join-Path $pf86 "Microsoft Visual Studio\Installer\vswhere.exe"
    if (-not (Test-Path $vswhere)) {
        Fail "No Visual Studio found: $vswhere does not exist. Install the Visual Studio Build Tools (BUILD.md) or set ENGINE_VS_INSTALL_DIR."
    }
    $vs = (& $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath -utf8 |
        Select-Object -First 1)
    if (-not $vs) {
        Fail "vswhere found no Visual Studio with the C++ x64 tools (component Microsoft.VisualStudio.Component.VC.Tools.x86.x64). Install the C++ build tools workload (BUILD.md) or set ENGINE_VS_INSTALL_DIR."
    }
    $vs = $vs.Trim()
}
$versionFile = Join-Path $vs "VC\Auxiliary\Build\Microsoft.VCToolsVersion.default.txt"
if (-not (Test-Path $versionFile)) { Fail "Visual Studio at $vs has no $versionFile`: it lacks the C++ tools." }
$msvcVersion = (Get-Content $versionFile -TotalCount 1).Trim()
$msvc = Join-Path $vs "VC\Tools\MSVC\$msvcVersion"
$msvcBin = Join-Path $msvc "bin\Hostx64\x64"
foreach ($tool in @("cl.exe", "link.exe")) {
    if (-not (Test-Path (Join-Path $msvcBin $tool))) { Fail "MSVC $msvcVersion`: $msvcBin\$tool not found." }
}

# The Windows SDK.
$sdk = Override "ENGINE_WINDOWS_SDK_DIR"
if ($sdk -eq "") {
    $key = Get-ItemProperty -Path "HKLM:\SOFTWARE\Microsoft\Windows Kits\Installed Roots" -Name KitsRoot10 -ErrorAction SilentlyContinue
    if ($null -eq $key -or -not (Test-Path (Join-Path $key.KitsRoot10 "Include"))) {
        Fail "No Windows SDK found: the registry value HKLM\SOFTWARE\Microsoft\Windows Kits\Installed Roots\KitsRoot10 is missing or names no Include directory. Install a Windows SDK (BUILD.md) or set ENGINE_WINDOWS_SDK_DIR."
    }
    $sdk = $key.KitsRoot10.TrimEnd('\', '/')
}
$sdkVersion = Override "ENGINE_WINDOWS_SDK_VERSION"
if ($sdkVersion -eq "") {
    $best = $null
    foreach ($dir in (Get-ChildItem -Directory (Join-Path $sdk "Include") -Filter "10.*")) {
        $v = $dir.Name
        if ((Test-Path (Join-Path $sdk "Include\$v\um\windows.h")) -and (Test-Path (Join-Path $sdk "Lib\$v\um\x64\kernel32.lib"))) {
            if ($null -eq $best -or [version]$v -gt [version]$best) { $best = $v }
        }
    }
    if ($null -eq $best) { Fail "The Windows SDK at $sdk has no version with Include\<v>\um\windows.h and Lib\<v>\um\x64\kernel32.lib." }
    $sdkVersion = $best
}
$mt = Join-Path $sdk "bin\$sdkVersion\x64\mt.exe"
if (-not (Test-Path $mt)) { Fail "Windows SDK $sdkVersion`: $mt not found." }

# A Developer Command Prompt that names another MSVC or SDK would mix headers and libraries: refuse, as the toolchain files do,
# and only warn when an override chose the other one on purpose. Paths compare with one slash style and no trailing slash.
function Normalized([string]$path) { return $path.Replace('/', '\').TrimEnd('\').ToLower() }
function CheckPrompt([string]$what, [string]$fromEnv, [string]$found, [bool]$overridden) {
    if (-not $fromEnv -or ((Normalized $fromEnv) -eq (Normalized $found))) { return }
    if ($overridden) {
        [Console]::Error.WriteLine("bootstrap.ps1: warning: this shell's Developer Command Prompt names $what $fromEnv, but the override selects $found.")
    } else {
        Fail "This shell's Developer Command Prompt names $what $fromEnv, but the bootstrap found $found. Run from a plain shell, or set ENGINE_VS_INSTALL_DIR / ENGINE_WINDOWS_SDK_DIR / ENGINE_WINDOWS_SDK_VERSION to what you mean."
    }
}
$vsOverridden = (Override "ENGINE_VS_INSTALL_DIR") -ne ""
$sdkOverridden = ((Override "ENGINE_WINDOWS_SDK_DIR") -ne "") -or ((Override "ENGINE_WINDOWS_SDK_VERSION") -ne "")
CheckPrompt "MSVC" $env:VCToolsInstallDir $msvc $vsOverridden
CheckPrompt "the Windows SDK at" $env:WindowsSdkDir $sdk $sdkOverridden
CheckPrompt "Windows SDK version" $env:WindowsSDKVersion $sdkVersion $sdkOverridden

$includeDirs = @("$msvc\include", "$sdk\Include\$sdkVersion\ucrt", "$sdk\Include\$sdkVersion\um", "$sdk\Include\$sdkVersion\shared",
    "$sdk\Include\$sdkVersion\winrt")
$libDirs = @("$msvc\lib\x64", "$sdk\Lib\$sdkVersion\ucrt\x64", "$sdk\Lib\$sdkVersion\um\x64")

$outDir = Split-Path -Parent $Out
New-Item -ItemType Directory -Force -Path $outDir | Out-Null
$tmp = "$Out.tmp.exe"
$objDir = Join-Path $outDir "obj"
New-Item -ItemType Directory -Force -Path $objDir | Out-Null

$arguments = @("/nologo", "/std:c++20", "/utf-8", "/permissive-", "/Zc:__cplusplus", "/Zc:preprocessor", "/EHs-c-", "/GR-", "/GS-",
    "/D_HAS_EXCEPTIONS=0", "/DNOMINMAX", "/DWIN32_LEAN_AND_MEAN", "/DUNICODE", "/D_UNICODE", "/D_CRT_SECURE_NO_WARNINGS", "/fp:precise",
    "/W4", "/WX", "/wd4324", "/Zi", "/O2", "/MD", "/external:W0")
foreach ($d in $includeDirs) { $arguments += "/external:I$d" }
$arguments += @("/I$root\engine\foundation", "/I$root\engine", "/I$root\tools\vsebuild", "/I$root\third_party\kwsys_regex", "/Fo$objDir\vsebuild.obj", "/Fd$objDir\vsebuild.pdb",
    "$root\tools\vsebuild\bootstrap.cpp", "/Fe$tmp", "/link", "/SUBSYSTEM:CONSOLE")
foreach ($d in $libDirs) { $arguments += "/LIBPATH:$d" }
# The system libraries the foundation's Windows sources call into (foundation_base and foundation_io link the same:
# BCryptGenRandom, the session and user calls, the registry, the shell's known folders, COM).
$arguments += @("bcrypt.lib", "user32.lib", "wtsapi32.lib", "advapi32.lib", "shell32.lib", "ole32.lib")

# cl and link also read INCLUDE and LIB: clear them for this process, so only the directories above are used.
$env:INCLUDE = ""
$env:LIB = ""

$cl = Join-Path $msvcBin "cl.exe"
Write-Host "bootstrap.ps1: $cl $($arguments -join ' ')"
& $cl @arguments
if ($LASTEXITCODE -ne 0) { Fail "cl failed (exit $LASTEXITCODE)" }
& $mt -nologo -manifest (Join-Path $root "engine\foundation\os\windows\engine.manifest") "-outputresource:$tmp;#1"
if ($LASTEXITCODE -ne 0) { Fail "mt failed (exit $LASTEXITCODE)" }
Move-Item -Force $tmp $Out
Write-Host "bootstrap.ps1: built $Out"
