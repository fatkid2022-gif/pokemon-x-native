[CmdletBinding()]
param([Parameter(Mandatory)][string]$Archive)

# Run in Windows PowerShell -STA. Use only a synthetic one-instruction ARM program.
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName PresentationFramework
Add-Type -AssemblyName System.IO.Compression.FileSystem
$root = Join-Path ([IO.Path]::GetTempPath()) ('Jeux ' + [char]0xe9 + '-' + [guid]::NewGuid().ToString('N'))
$folder = [IO.Path]::Combine($root, 'Pokemon X')
$oldPath = $env:PATH
$oldCC = $env:CC
$oldContext = [Threading.SynchronizationContext]::Current
$window = $null

function Open-TestMenu {
    $script:profiles = $assembly.GetType('Profiles', $true).GetConstructors($flags)[0].Invoke(@($folder.PSObject.BaseObject))
    $script:menu = $menuType.GetConstructors($flags)[0].Invoke(@($profiles))
    $script:window = $menuType.GetField('Window', $flags).GetValue($menu)
}

function Invoke-Setup([string]$Path) {
    $task = $menuType.GetMethod('PrepareGame', $flags).Invoke($menu, @($Path.PSObject.BaseObject))
    $timer = [Diagnostics.Stopwatch]::StartNew()
    while (!$task.IsCompleted) {
        if ($timer.Elapsed.TotalSeconds -gt 90) { throw 'First launch timed out' }
        $window.Dispatcher.Invoke([Windows.Threading.DispatcherPriority]::Background, [Action]{})
        Start-Sleep -Milliseconds 10
    }
    $task.GetAwaiter().GetResult() | Out-Null
    if (Get-ChildItem -LiteralPath $folder -Filter '.setup-*' -Force) { throw 'Temporary build files were left behind' }
}

try {
    [IO.Compression.ZipFile]::ExtractToDirectory((Resolve-Path -LiteralPath $Archive).Path, $root)
    $env:PATH = [Environment]::SystemDirectory
    $env:CC = 'no-system-compiler.exe'
    if (Get-ChildItem -LiteralPath $folder -Filter '*.ps1') { throw 'Unexpected script in ZIP' }
    $config = Join-Path $folder 'player.toml'
    $library = Join-Path $folder '0004000000055D00.dll'
    if ((Test-Path $config) -or (Test-Path $library)) { throw 'Local files in clean ZIP' }
    $launcher = Join-Path $folder 'Pokemon X.exe'
    # Also exercise Main and the real WPF message loop from the extracted archive.
    $app = Start-Process -FilePath $launcher -WorkingDirectory $root -PassThru
    try {
        if (!$app.WaitForInputIdle(20000) -or $app.HasExited) { throw 'Launcher did not start' }
        for ($i = 0; $i -lt 100 -and $app.MainWindowHandle -eq [IntPtr]::Zero; $i++) {
            Start-Sleep -Milliseconds 100
            $app.Refresh()
        }
        if (!$app.CloseMainWindow() -or !$app.WaitForExit(10000) -or $app.ExitCode -ne 0) {
            throw 'Launcher did not close normally'
        }
    } finally {
        if (!$app.HasExited) { $app.Kill(); $app.WaitForExit() }
        $app.Dispose()
    }
    $assembly = [Reflection.Assembly]::Load([IO.File]::ReadAllBytes($launcher))
    $flags = [Reflection.BindingFlags]'Instance, NonPublic'
    $menuType = $assembly.GetType('SaveMenu', $true)
    [Threading.SynchronizationContext]::SetSynchronizationContext([Windows.Threading.DispatcherSynchronizationContext]::new())
    Open-TestMenu
    if ($window.FindName('SetupPage').Visibility -ne 'Visible' -or
        $window.FindName('Navigation').Visibility -ne 'Collapsed') { throw 'First-run view not shown' }

    $image = Join-Path $root ("Test d'installation " + [char]0xf1 + '.3ds')
    # Synthetic NCSD containing the minimal CXI from recomp_frontend_test.cpp.
    $bytes = [byte[]]::new(0xa04)
    [Text.Encoding]::ASCII.GetBytes('NCSD').CopyTo($bytes, 0x100)
    $bytes[0x120] = 1
    [Text.Encoding]::ASCII.GetBytes('NCCH').CopyTo($bytes, 0x300)
    $bytes[0x38f] = 4
    $bytes[0x3a0] = 3
    [Text.Encoding]::ASCII.GetBytes('test').CopyTo($bytes, 0x400)
    $bytes[0x412] = 0x10
    $bytes[0x414] = 1
    $bytes[0x418] = 4
    [Text.Encoding]::ASCII.GetBytes('.code').CopyTo($bytes, 0x800)
    $bytes[0x80c] = 4
    ([byte[]](0x1e, 0xff, 0x2f, 0xe1)).CopyTo($bytes, 0xa00)
    [IO.File]::WriteAllBytes($image, $bytes)
    Invoke-Setup $image
    if (!$window.FindName('SetupMessage').Text -or (Test-Path $config) -or (Test-Path $library)) {
        throw 'A different title was accepted'
    }

    [BitConverter]::GetBytes([uint64]0x0004000000055D00).CopyTo($bytes, 0x318)
    [IO.File]::WriteAllBytes($image, $bytes)
    $clang = Join-Path $folder 'compiler\bin\clang.exe'
    Move-Item -LiteralPath $clang -Destination "$clang.missing"
    Invoke-Setup $image
    if ($window.FindName('SetupMessage').Text -notlike '*ZIP*' -or (Test-Path $config)) {
        throw 'Missing compiler should request full extraction'
    }
    Move-Item -LiteralPath "$clang.missing" -Destination $clang
    Invoke-Setup $image
    if ($window.FindName('SetupPage').Visibility -ne 'Collapsed' -or
        $window.FindName('PartiesOverview').Visibility -ne 'Visible') {
        throw ('First launch failed: ' + $window.FindName('SetupMessage').Text)
    }
    if ((Get-Item $library).Length -lt 1024 -or [IO.File]::ReadAllBytes($library)[0] -ne 0x4d) {
        throw 'No compiled Windows DLL'
    }
    if (![IO.File]::ReadAllText($config).Contains($image.Replace('\', '/'))) { throw 'Incorrect game path' }
    $window.Close()
    Open-TestMenu
    if ($window.FindName('SetupPage').Visibility -ne 'Collapsed') { throw 'Second launch requested another build' }

    $type = $profiles.GetType()
    $none = [Enum]::Parse($assembly.GetType('RandomOptions'), 'None')
    $rate = $window.FindName('EditorShiny').Items[0]
    $slot = $type.GetMethod('Create', $flags).Invoke($profiles, @('Test', $none, $rate, [Threading.CancellationToken]::None))
    $profilePath = $type.GetMethod('Prepare', $flags).Invoke($profiles, @($slot))
    if (![IO.File]::ReadAllText($profilePath).Contains($image.Replace('\', '/'))) { throw 'Profile missing game path' }
    [IO.File]::AppendAllText($config, [Environment]::NewLine + '# preserve settings')
    $window.Close()
    Remove-Item -LiteralPath $image
    Open-TestMenu
    if ($window.FindName('SetupPage').Visibility -ne 'Visible') { throw 'Missing dump was ignored' }
    $moved = Join-Path $root 'New game.cxi'
    [IO.File]::WriteAllBytes($moved, [byte[]]$bytes[0x200..0xa03])
    Invoke-Setup $moved
    $profilePath = $profiles.GetType().GetMethod('Prepare', $flags).Invoke($profiles, @($slot))
    if (![IO.File]::ReadAllText($profilePath).Contains($moved.Replace('\', '/')) -or
        ![IO.File]::ReadAllText($config).Contains('# preserve settings')) { throw 'Repair lost the profile or settings' }
    Write-Host 'Clean ZIP passed: WPF first launch, invalid title, portable .3ds and .cxi builds, restart, profile and repair.'
}
catch {
    $log = Join-Path $folder 'preparation.log'
    if (Test-Path $log) { Get-Content -LiteralPath $log -TotalCount 40 }
    throw
}
finally {
    if ($window) { $window.Close() }
    [Threading.SynchronizationContext]::SetSynchronizationContext($oldContext)
    $env:PATH = $oldPath
    $env:CC = $oldCC
    if (Test-Path -LiteralPath $root) { Remove-Item -LiteralPath $root -Recurse -Force }
}
