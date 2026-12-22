[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$BaseApp,
    [string]$RuntimeBuild = "$PSScriptRoot/../../.build/windows",
    [string]$Clang = 'clang.exe'
)

$ErrorActionPreference = 'Stop'
$framework = Join-Path $env:WINDIR 'Microsoft.NET\Framework64\v4.0.30319'
$wpf = Join-Path $framework 'WPF'
$stage = Join-Path $PSScriptRoot '../../dist/windows'
$sdl = (Resolve-Path -LiteralPath (Join-Path $RuntimeBuild '_deps')).Path
$base = (Resolve-Path -LiteralPath $BaseApp).Path
New-Item -ItemType Directory -Force -Path $stage | Out-Null
$assets = Join-Path $stage 'assets'
New-Item -ItemType Directory -Force -Path $assets | Out-Null

$launcher = [Reflection.Assembly]::Load([IO.File]::ReadAllBytes((Join-Path $base 'Pokemon X.exe')))
foreach ($resource in 'Icon.png', 'Kalos.png') {
    $resourceStream = $launcher.GetManifestResourceStream($resource)
    if (-not $resourceStream) { throw "Missing resource $resource in the base launcher." }
    try {
        $assetFile = [IO.File]::Create((Join-Path $assets $resource))
        try { $resourceStream.CopyTo($assetFile) } finally { $assetFile.Dispose() }
    } finally {
        $resourceStream.Dispose()
    }
}

Push-Location -LiteralPath $PSScriptRoot
try {
    $gamepadLibraries = 'm','kernel32','user32','gdi32','winmm','imm32','ole32','oleaut32','version','uuid','advapi32','setupapi','shell32','dinput8'
    $gamepadFlags = $gamepadLibraries | ForEach-Object { '-l' + $_ }
    & $clang -O2 -shared -static "-I$sdl/sdl3-src/include" Gamepad.c "$sdl/sdl3-build/libSDL3.a" @gamepadFlags -o "$stage/launcher-gamepad.dll"
    if ($LASTEXITCODE -ne 0) { throw "Gamepad compilation failed ($LASTEXITCODE)." }

    & (Join-Path $framework 'csc.exe') /nologo /target:winexe /platform:x64 /optimize+ /codepage:65001 /utf8output `
        "/out:$stage\Pokemon X.exe" "/win32icon:$base\Pokemon X.ico" `
        "/reference:$wpf\PresentationFramework.dll" "/reference:$wpf\PresentationCore.dll" `
        "/reference:$wpf\WindowsBase.dll" "/reference:$framework\System.Xaml.dll" /reference:System.Xml.Linq.dll `
        /resource:Menu.xaml "/resource:$assets\Icon.png,Icon.png" "/resource:$assets\Kalos.png,Kalos.png" /resource:Scancodes.tsv `
        Launcher.cs GameSetup.cs GameSettings.cs SaveMenu.cs MenuGamepad.cs Profiles.cs Randomizer.cs
    if ($LASTEXITCODE -ne 0) { throw "Launcher compilation failed ($LASTEXITCODE)." }
}
finally {
    Pop-Location
}
