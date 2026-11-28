# SPDX-License-Identifier: AGPL-3.0-only
#Requires -Version 7.0
param(
    [string] $Archives = (Join-Path $PSScriptRoot '../vendor'),
    [string] $Work = (Join-Path $PSScriptRoot '../build/sf2palette-release'),
    [switch] $Download
)

$ErrorActionPreference = 'Stop'
$project = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$workRoot = [IO.Path]::GetFullPath($Work)
$archiveRoot = [IO.Path]::GetFullPath($Archives)
$sources = Join-Path $workRoot 'sources'
$prefix = Join-Path $workRoot 'deps'
$fluidPrefix = Join-Path $workRoot 'fluid'
$runtimePrefix = Join-Path $workRoot 'runtime'
$manifest = Get-Content -Raw (Join-Path $PSScriptRoot 'release-sources.json') | ConvertFrom-Json
$sourceByName = @{}

function Invoke-CMake {
    & cmake @args
    if ($LASTEXITCODE -ne 0) { throw "CMake exited with code $LASTEXITCODE." }
}

function Build-Dependency($name, $installPrefix, [string[]] $options) {
    $buildDir = Join-Path $workRoot $name
    Invoke-CMake -S $sourceByName[$name] -B $buildDir -G Ninja `
        '-DCMAKE_BUILD_TYPE=Release' '-DCMAKE_POLICY_VERSION_MINIMUM=3.5' `
        "-DCMAKE_INSTALL_PREFIX=$installPrefix" "-DCMAKE_PREFIX_PATH=$prefix" @options
    Invoke-CMake --build $buildDir --parallel 4
    Invoke-CMake --install $buildDir
}

New-Item -ItemType Directory -Force $archiveRoot, $sources | Out-Null
Add-Type -AssemblyName System.IO.Compression.FileSystem
foreach ($entry in $manifest) {
    $archive = Join-Path $archiveRoot $entry.file
    if ($Download -and !(Test-Path -LiteralPath $archive)) {
        & curl.exe --fail --location --silent --show-error $entry.url --output $archive
        if ($LASTEXITCODE -ne 0) { throw "Download failed for $($entry.file)." }
    }
    $hash = (Get-FileHash -LiteralPath $archive -Algorithm SHA256).Hash
    if ($hash -ne $entry.sha256 -and $hash -ne $entry.redistributedSha256) {
        throw "Unexpected SHA-256 for $archive."
    }
    $sourceByName[$entry.name] = Join-Path $sources $entry.directory
    [IO.Compression.ZipFile]::ExtractToDirectory($archive, $sources, $true)
}

Build-Dependency 'Ogg' $prefix @('-DBUILD_SHARED_LIBS=OFF', '-DBUILD_TESTING=OFF')
Build-Dependency 'Vorbis' $prefix @('-DBUILD_SHARED_LIBS=OFF', '-DBUILD_TESTING=OFF')
Build-Dependency 'FLAC' $prefix @(
    '-DBUILD_SHARED_LIBS=OFF', '-DBUILD_TESTING=OFF', '-DBUILD_CXXLIBS=OFF',
    '-DBUILD_PROGRAMS=OFF', '-DBUILD_EXAMPLES=OFF', '-DBUILD_DOCS=OFF', '-DINSTALL_MANPAGES=OFF'
)
Build-Dependency 'Opus' $prefix @('-DOPUS_BUILD_SHARED_LIBRARY=OFF', '-DOPUS_BUILD_TESTING=OFF')
Build-Dependency 'libsndfile' $prefix @(
    '-DBUILD_SHARED_LIBS=ON', '-DENABLE_EXTERNAL_LIBS=ON', '-DENABLE_MPEG=OFF',
    '-DCMAKE_C_FLAGS=/DFLAC__NO_DLL',
    '-DBUILD_PROGRAMS=OFF', '-DBUILD_EXAMPLES=OFF', '-DBUILD_TESTING=OFF', '-DENABLE_CPACK=OFF'
)

$gcem = Join-Path $sourceByName['GCEM'] 'include'
Build-Dependency 'FluidSynth' $fluidPrefix @(
    '-DBUILD_SHARED_LIBS=ON', '-Dosal=cpp11', "-DGCEM_INCLUDE_DIR=$gcem",
    '-DCMAKE_INSTALL_SYSTEM_RUNTIME_LIBS_SKIP=TRUE',
    '-Denable-libsndfile=ON', '-Denable-floats=ON', '-Denable-openmp=OFF',
    '-Denable-network=OFF', '-Denable-sdl3=OFF', '-Denable-signalsmith=OFF',
    '-Denable-alsa=OFF', '-Denable-dbus=OFF', '-Denable-jack=OFF', '-Denable-ladspa=OFF',
    '-Denable-oss=OFF', '-Denable-pulseaudio=OFF', '-Denable-pipewire=OFF', '-Denable-readline=OFF'
)
$runtimeBin = Join-Path $runtimePrefix 'bin'
New-Item -ItemType Directory -Force $runtimeBin | Out-Null
Copy-Item -LiteralPath (Join-Path $fluidPrefix 'include') -Destination $runtimePrefix -Recurse -Force
Copy-Item -LiteralPath (Join-Path $fluidPrefix 'bin/libfluidsynth-3.dll'), (Join-Path $prefix 'bin/sndfile.dll') `
    -Destination $runtimeBin -Force

$pluginBuild = Join-Path $workRoot 'plugin'
$juce = $sourceByName['JUCE']
Invoke-CMake -S $project -B $pluginBuild -G Ninja -DCMAKE_BUILD_TYPE=Release `
    "-DFETCHCONTENT_SOURCE_DIR_JUCE=$juce" "-DFETCHCONTENT_SOURCE_DIR_FLUIDSYNTH=$runtimePrefix"
Invoke-CMake --build $pluginBuild --parallel 4
& ctest --test-dir $pluginBuild --output-on-failure
if ($LASTEXITCODE -ne 0) { throw 'Release tests failed.' }
