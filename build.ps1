# OpenNeXAS Build Script
# Builds both the C++ core library and the C# Avalonia player

param(
    [ValidateSet("Debug", "Release")]
    [string]$Configuration = "Debug",
    # Publish a standalone single-file OpenNeXAS.exe (automatically enabled for Release).
    [switch]$SingleFile,
    # Also build libnexas_core.so for arm64-v8a/x86_64 with the NDK and package a signed APK (CoreCLR).
    [switch]$Android,
    # Also build libnexas_core.so with g++ in WSL and publish a self-contained linux-x64 player.
    [switch]$Linux,
    # A release's version (0.2.0): stamped into the players (AppVersion, so they look for newer
    # releases) and their packages written to build\release as the updater expects them:
    # OpenNeXAS-<version>-windows-x64.zip, -linux-x64.tar.gz (a folder OpenNeXAS/), -android.apk.
    [string]$Version = "",
    # Optional overrides for CI or custom tool locations (auto-detected when omitted).
    [string]$VsDir = "",
    [string]$CMake = "",
    [string]$Generator = "",
    [string]$VcpkgToolchain = "",
    [string]$Ndk = ""
)

# Native tools write warnings to stderr; in Windows PowerShell 5.1 "Stop" would
# turn those into terminating errors, so failures are checked via $LASTEXITCODE.
$ErrorActionPreference = "Continue"
$Root = $PSScriptRoot
$VersionArgs = @()
if ($Version) { $VersionArgs = @("-p:Version=$Version") }
$ReleaseOut = "$Root\build\release"
if ($Version) { New-Item -ItemType Directory -Force $ReleaseOut | Out-Null }

# --- Paths (auto-detected, overridable for CI) ---
if (-not $VsDir) {
    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    if (Test-Path $vswhere) {
        $VsDir = (& $vswhere -latest -prerelease -products * -requires Microsoft.VisualStudio.Component.VC.CMake.Project -property installationPath 2>$null | Select-Object -First 1)
        if (-not $VsDir) {
            $VsDir = (& $vswhere -latest -prerelease -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath 2>$null | Select-Object -First 1)
        }
    }
    if (-not $VsDir -and (Test-Path "C:\Program Files\Microsoft Visual Studio\18\Community")) {
        $VsDir = "C:\Program Files\Microsoft Visual Studio\18\Community"
    }
}
if (-not $CMake) {
    $vsCMake = if ($VsDir) { "$VsDir\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe" } else { "" }
    if ($vsCMake -and (Test-Path $vsCMake)) { $CMake = $vsCMake }
    elseif (Get-Command cmake -ErrorAction SilentlyContinue) { $CMake = (Get-Command cmake).Source }
    else { throw "cmake not found; pass -CMake or install Visual Studio CMake tools" }
}
if (-not $VcpkgToolchain) {
    foreach ($vcpkgDir in @($env:VCPKG_ROOT, $env:VCPKG_INSTALLATION_ROOT, "C:\vcpkg")) {
        if ($vcpkgDir -and (Test-Path "$vcpkgDir\scripts\buildsystems\vcpkg.cmake")) {
            $VcpkgToolchain = "$vcpkgDir\scripts\buildsystems\vcpkg.cmake"
            break
        }
    }
}
$CppSrc = "$Root\src\OpenNeXAS.Core"
$CppBuild = "$Root\build\cpp-$Configuration"
$DotnetOut = "$Root\build\dotnet-$Configuration"

# --- 1. Build C++ Core ---
Write-Host "=== Building C++ Core ===" -ForegroundColor Cyan

if (-not (Test-Path $CppBuild)) {
    New-Item -ItemType Directory -Force $CppBuild | Out-Null
}

$cmakeArgs = @("-S", $CppSrc, "-B", $CppBuild)
if ($Generator) { $cmakeArgs += @("-G", $Generator, "-A", "x64") }
elseif (-not (Test-Path "$CppBuild\CMakeCache.txt")) { $cmakeArgs += @("-A", "x64") }
if ($VcpkgToolchain) {
    $cmakeArgs += @("-DCMAKE_TOOLCHAIN_FILE=$VcpkgToolchain", "-DVCPKG_TARGET_TRIPLET=x64-windows")
}
& $CMake @cmakeArgs
if ($LASTEXITCODE -ne 0) { throw "CMake configure failed" }

& $CMake --build $CppBuild --config $Configuration
if ($LASTEXITCODE -ne 0) { throw "CMake build failed" }

# Find the built DLL
$DllPath = Get-ChildItem "$CppBuild\$Configuration\nexas_core.dll" -ErrorAction SilentlyContinue |
           Select-Object -First 1
if (-not $DllPath) {
    $DllPath = Get-ChildItem "$CppBuild\nexas_core.dll" -ErrorAction SilentlyContinue |
               Select-Object -First 1
}

Write-Host "Built: $($DllPath.FullName)" -ForegroundColor Green

# --- 2. Build C# Desktop ---
Write-Host "=== Building C# Desktop ===" -ForegroundColor Cyan

dotnet build "$Root\src\OpenNeXAS.Player.Desktop\OpenNeXAS.Player.Desktop.csproj" -c $Configuration -o $DotnetOut @VersionArgs
if ($LASTEXITCODE -ne 0) { throw "dotnet build failed" }

# --- 3. Copy native DLLs to output ---
if ($DllPath) {
    Copy-Item $DllPath.FullName "$DotnetOut\nexas_core.dll" -Force
    Write-Host "Copied nexas_core.dll to $DotnetOut" -ForegroundColor Green

    # zlib DLL is copied next to nexas_core.dll by vcpkg (zlibd1.dll for Debug, zlib1.dll for Release)
    $VcpkgBin = $DllPath.DirectoryName
    foreach ($dep in @("zlib1.dll", "zlibd1.dll")) {
        $depPath = Join-Path $VcpkgBin $dep
        if (Test-Path $depPath) {
            Copy-Item $depPath "$DotnetOut\$dep" -Force
            Write-Host "Copied $dep to $DotnetOut" -ForegroundColor Green
        }
    }
}

# --- 3b. Publish single-file standalone Windows EXE ---
$PublishExe = $null
if ($SingleFile -or $Configuration -eq "Release") {
    Write-Host "=== Publishing Single-File Windows EXE ===" -ForegroundColor Cyan
    $PublishOut = "$Root\build\publish"
    if (Test-Path $PublishOut) { Remove-Item -Recurse -Force $PublishOut }
    $pubArgs = @("$Root\src\OpenNeXAS.Player.Desktop\OpenNeXAS.Player.Desktop.csproj", "-c", $Configuration, "-r", "win-x64", "-o", $PublishOut)
    if ($Configuration -eq "Release") { $pubArgs += @("-p:DebugType=None", "-p:DebugSymbols=false") }
    $pubArgs += $VersionArgs
    dotnet publish @pubArgs
    if ($LASTEXITCODE -ne 0) { throw "Single-file publish failed" }
    $PublishExe = Join-Path $PublishOut "OpenNeXAS.exe"
    if (Test-Path $PublishExe) {
        $mb = [math]::Round((Get-Item $PublishExe).Length / 1MB, 1)
        Write-Host "Published single EXE: $PublishExe ($mb MB)" -ForegroundColor Green
        if ($Version) {
            # The zip holds the files themselves (AppUpdater finds OpenNeXAS.exe in it)
            $zip = "$ReleaseOut\OpenNeXAS-$Version-windows-x64.zip"
            if (Test-Path $zip) { Remove-Item $zip }
            Compress-Archive -Path $PublishExe, "$Root\LICENSE", "$Root\THIRD-PARTY-NOTICES.md" -DestinationPath $zip
            Write-Host "Release: $zip" -ForegroundColor Green
        }
    }
}

# --- 4. Android: native core per ABI + APK ---
if ($Android) {
    Write-Host "=== Building Android ===" -ForegroundColor Cyan
    if (-not $Ndk) {
        foreach ($cand in @($env:ANDROID_NDK_HOME, $env:ANDROID_NDK_ROOT,
                            $(if ($env:ANDROID_HOME) { "$env:ANDROID_HOME\ndk-bundle" }),
                            "C:\Program Files (x86)\Android\android-sdk\ndk-bundle")) {
            if ($cand -and (Test-Path "$cand\build\cmake\android.toolchain.cmake")) { $Ndk = $cand; break }
        }
    }
    if (-not $Ndk) { throw "Android NDK not found; pass -Ndk or set ANDROID_NDK_HOME" }
    $Ninja = if ($VsDir -and (Test-Path "$VsDir\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja\ninja.exe")) {
        "$VsDir\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja\ninja.exe"
    } elseif (Get-Command ninja -ErrorAction SilentlyContinue) {
        (Get-Command ninja).Source
    } else {
        throw "ninja not found"
    }
    foreach ($abi in @("arm64-v8a", "x86_64")) {
        $out = "$Root\build\android-$abi"
        & $CMake -S $CppSrc -B $out -G Ninja "-DCMAKE_MAKE_PROGRAM=$Ninja" `
            "-DCMAKE_TOOLCHAIN_FILE=$Ndk\build\cmake\android.toolchain.cmake" `
            "-DANDROID_ABI=$abi" "-DANDROID_PLATFORM=android-24" "-DCMAKE_BUILD_TYPE=Release"
        if ($LASTEXITCODE -ne 0) { throw "CMake configure failed ($abi)" }
        & $CMake --build $out
        if ($LASTEXITCODE -ne 0) { throw "CMake build failed ($abi)" }
    }
    $apkArgs = @()
    # (the version code: the hour of the build, so a newer APK installs over an older one)
    $hour = [int][math]::Floor(([DateTimeOffset]::UtcNow.ToUnixTimeSeconds()) / 3600)
    if ($Version) { $apkArgs = @("-p:Version=$Version", "-p:ApplicationDisplayVersion=$Version", "-p:ApplicationVersion=$hour") }
    dotnet build "$Root\src\OpenNeXAS.Player.Android" -c $Configuration -t:SignAndroidPackage @apkArgs
    if ($LASTEXITCODE -ne 0) { throw "APK build failed" }
    Write-Host "APK: src\OpenNeXAS.Player.Android\bin\$Configuration\net11.0-android\com.opennexas.player-Signed.apk" -ForegroundColor Green
    if ($Version) {
        Copy-Item "$Root\src\OpenNeXAS.Player.Android\bin\$Configuration\net11.0-android\com.opennexas.player-Signed.apk" "$ReleaseOut\OpenNeXAS-$Version-android.apk" -Force
        Write-Host "Release: $ReleaseOut\OpenNeXAS-$Version-android.apk" -ForegroundColor Green
    }
}

# --- 5. Linux: native core via WSL + self-contained publish ---
if ($Linux) {
    Write-Host "=== Building Linux ===" -ForegroundColor Cyan
    $LinuxOut = "$Root\build\linux-x64"
    dotnet publish "$Root\src\OpenNeXAS.Player.Desktop" -c $Configuration -r linux-x64 --self-contained -o $LinuxOut @VersionArgs
    if ($LASTEXITCODE -ne 0) { throw "linux-x64 publish failed" }
    # Needs cmake, g++ and zlib1g-dev inside the default WSL distro.
    $WslRoot = (wsl wslpath -a ($Root -replace '\\', '/')).Trim()
    wsl --cd $WslRoot -- sh -c "cmake -S src/OpenNeXAS.Core -B build/linux-cpp -DCMAKE_BUILD_TYPE=Release && cmake --build build/linux-cpp --target nexas_core -j && cp build/linux-cpp/libnexas_core.so build/linux-x64/libnexas_core.so"
    if ($LASTEXITCODE -ne 0) { throw "WSL native build failed" }
    Write-Host "Linux: build\linux-x64\OpenNeXAS (needs libpulse-simple0 for sound)" -ForegroundColor Green
    if ($Version) {
        # The tar.gz holds a folder OpenNeXAS/ with the program's files (AppUpdater copies them in place)
        $stage = "$Root\build\release-linux"
        if (Test-Path $stage) { Remove-Item -Recurse -Force $stage }
        New-Item -ItemType Directory -Force "$stage\OpenNeXAS" | Out-Null
        Copy-Item "$LinuxOut\*" "$stage\OpenNeXAS" -Recurse
        Copy-Item "$Root\LICENSE", "$Root\THIRD-PARTY-NOTICES.md" "$stage\OpenNeXAS"
        tar -czf "$ReleaseOut\OpenNeXAS-$Version-linux-x64.tar.gz" -C $stage OpenNeXAS
        Write-Host "Release: $ReleaseOut\OpenNeXAS-$Version-linux-x64.tar.gz" -ForegroundColor Green
    }
}

Write-Host ""
Write-Host "=== Build Complete ===" -ForegroundColor Green
if ($PublishExe -and (Test-Path $PublishExe)) {
    Write-Host "Single EXE: $PublishExe" -ForegroundColor Green
}
Write-Host "Desktop: dotnet run --project src\OpenNeXAS.Player.Desktop -c $Configuration"
Write-Host "Android: .\build.ps1 -Configuration Release -Android   (install the APK with adb install)"
Write-Host "Linux:   .\build.ps1 -Configuration Release -Linux"
