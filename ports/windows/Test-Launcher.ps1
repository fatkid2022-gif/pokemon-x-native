[CmdletBinding()]
param([Parameter(Mandatory)][string]$BaseApp)

# Run in 64-bit Windows PowerShell -STA. Never start the player or use real saves.
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName PresentationFramework
$exe = (Get-Item -LiteralPath (Join-Path $BaseApp 'Pokemon X.exe')).FullName
$assembly = [Reflection.Assembly]::Load([IO.File]::ReadAllBytes($exe))
$flags = [Reflection.BindingFlags]'Instance, NonPublic'
$profilesType = $assembly.GetType('Profiles', $true)
$menuType = $assembly.GetType('SaveMenu', $true)
$get = $profilesType.GetMethod('Get', $flags)
$prepare = $profilesType.GetMethod('Prepare', $flags)
$openEditor = $menuType.GetMethod('OpenEditor', $flags)
$submitEditor = $menuType.GetMethod('SubmitEditor', $flags)

function Assert-ShinyRolls([string]$Path, [int]$Expected) {
    $section = ''
    $count = 0
    foreach ($line in [IO.File]::ReadAllLines($Path)) {
        if ($line -match '^\[(.+)\]$') { $section = $Matches[1] }
        if ($line -match '^shiny_rolls\s*=\s*(.+)$') {
            if ($section -ne 'game' -or $Matches[1] -ne "$Expected") {
                throw "Expected [game] shiny_rolls = $Expected in $Path, got [$section] $line"
            }
            $count++
        }
    }
    if ($count -ne 1) { throw "Expected one shiny_rolls entry in $Path, got $count" }
}

$root = [IO.Path]::Combine([IO.Path]::GetTempPath(), 'pokemon-launcher-' + [guid]::NewGuid().ToString('N'))
$window = $null
try {
    # Slot 1 predates named profiles and uses the root configuration.
    $saveDir = Join-Path $root 'user\savedata\0004000000055D00'
    [void][IO.Directory]::CreateDirectory($saveDir)
    $save = [byte[]]::new(0x65600)
    [BitConverter]::GetBytes(0x42454546).CopyTo($save, $save.Length - 0x1F0)
    [IO.File]::WriteAllBytes((Join-Path $saveDir 'main'), $save)
    [IO.File]::WriteAllText((Join-Path $root 'player.toml'), "[game]`nuser = 'user'`n[video]`nbetween = true`n")

    # Load the actual embedded XAML, images, scancodes and editor bindings.
    $profiles = $profilesType.GetConstructors($flags)[0].Invoke(@($root))
    $menu = $menuType.GetConstructors($flags)[0].Invoke(@($profiles))
    $window = $menuType.GetField('Window', $flags).GetValue($menu)
    $combo = $window.FindName('EditorShiny')
    $rolls = @(0, 4, 16, 65, 264, 1184, 2848)
    if ($combo.Items.Count -ne $rolls.Count) { throw 'Expected seven shiny presets' }

    # Editing an existing slot saves synchronously and never invokes Play.
    for ($i = 0; $i -lt $rolls.Count; $i++) {
        $profile = $get.Invoke($profiles, @(1))
        if ($null -eq $profile) { throw 'Legacy save was ignored' }
        $openEditor.Invoke($menu, @($profile))
        if ($combo.SelectedIndex -ne [Math]::Max(0, $i - 1)) { throw "Wrong preset before edit $i" }
        $combo.SelectedIndex = $i
        $submitEditor.Invoke($menu, $null)
        Assert-ShinyRolls ($prepare.Invoke($profiles, @(1))) $rolls[$i]
    }

    # Slot 2 must not inherit 2848 from the root configuration, even before Prepare.
    $openEditor.Invoke($menu, [object[]]::new(1))
    if ($combo.SelectedIndex -ne 0) { throw 'New game inherited the previous shiny preset' }
    $none = [Enum]::Parse($assembly.GetType('RandomOptions', $true), 'None')
    $create = $profilesType.GetMethod('Create', $flags)
    $slot = $create.Invoke($profiles, @('Classic', $none, $combo.SelectedItem, [Threading.CancellationToken]::None))
    if ($slot -ne 2) { throw 'Wrong slot for new profile' }
    Assert-ShinyRolls (Join-Path $root 'profiles\slot-2\player.toml') 0

    # Older randomized metadata has no shiny_rolls attribute. Keep the same seed.
    $random = Join-Path $root 'profiles\slot-3'
    [void][IO.Directory]::CreateDirectory($random)
    $metadata = Join-Path $random 'partie.xml'
    [IO.File]::WriteAllText($metadata, '<partie name="Wild" options="2" seed="123456" />')
    [IO.File]::WriteAllText((Join-Path $random 'player.toml'), "[game]`nuser = 'profiles/slot-3/user'`n")
    [IO.File]::WriteAllText((Join-Path $random 'randomized.cxi'), '')
    $profile = $get.Invoke($profiles, @(3))
    if ($null -eq $profile) { throw 'Missing randomized profile' }
    $openEditor.Invoke($menu, @($profile))
    if ($combo.SelectedIndex -ne 0) { throw 'Wrong preset on older randomized profile' }
    $combo.SelectedIndex = 3
    $submitEditor.Invoke($menu, $null)
    Assert-ShinyRolls ($prepare.Invoke($profiles, @(3))) 65
    $saved = ([xml][IO.File]::ReadAllText($metadata)).partie
    if ($saved.options -ne '2' -or $saved.seed -ne '123456') { throw 'Randomization changed' }
    Assert-ShinyRolls ($prepare.Invoke($profiles, @(2))) 0
    Assert-ShinyRolls ($prepare.Invoke($profiles, @(1))) 2848
    Write-Host 'WPF launcher, seven shiny presets, legacy profiles, seed and profile isolation passed.'
}
finally {
    if ($window) { $window.Close() }
    if (Test-Path -LiteralPath $root) { Remove-Item -LiteralPath $root -Recurse -Force }
}
