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

function Open-TestProfile([int]$Slot) {
    $savedProfile = $get.Invoke($profiles, @($Slot))
    if ($null -eq $savedProfile) { throw "Missing profile $Slot" }
    $openEditor.Invoke($menu, @($savedProfile))
}

function Assert-ShinyDenominator([string]$Path, [int]$Expected) {
    $section = ''
    $count = 0
    foreach ($line in [IO.File]::ReadAllLines($Path)) {
        if ($line -match '^\[(.+)\]$') { $section = $Matches[1] }
        if ($line -match '^shiny_denominator\s*=\s*(.+)$') {
            if ($section -ne 'game' -or $Matches[1] -ne "$Expected") {
                throw "Expected [game] shiny_denominator = $Expected in $Path, got [$section] $line"
            }
            $count++
        }
    }
    if ($count -ne 1) { throw "Expected one shiny_denominator entry in $Path, got $count" }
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
    [IO.File]::WriteAllText((Join-Path $root 'test.3ds'), 'fixture')
    [IO.File]::WriteAllText((Join-Path $root 'test.dll'), 'fixture')
    [IO.File]::WriteAllText((Join-Path $root 'player.toml'), "[game]`ngame = 'test.3ds'`nlibrary = 'test.dll'`nuser = 'user'`n[video]`nbetween = true`n")

    # Load the actual embedded XAML, images, scancodes and editor bindings.
    $profiles = $profilesType.GetConstructors($flags)[0].Invoke(@($root))
    $menu = $menuType.GetConstructors($flags)[0].Invoke(@($profiles))
    $window = $menuType.GetField('Window', $flags).GetValue($menu)
    $combo = $window.FindName('EditorShiny')
    $inputBox = $window.FindName('EditorShinyDenominator')
    $status = $window.FindName('EditorStatus')
    $rates = @(0, 2048, 1024, 512, 256, 128, 100, 64, 32, 16, 10, 8, 4, 2, 1)
    $custom = $rates.Count
    if ($combo.Items.Count -ne ($custom + 1)) { throw 'Expected 15 presets and a custom rate' }

    # Editing an existing slot saves synchronously and never invokes Play.
    for ($i = 0; $i -lt $rates.Count; $i++) {
        Open-TestProfile 1
        if ($combo.SelectedIndex -ne [Math]::Max(0, $i - 1)) { throw "Wrong preset before edit $i" }
        $combo.SelectedIndex = $i
        $submitEditor.Invoke($menu, $null)
        Assert-ShinyDenominator ($prepare.Invoke($profiles, @(1))) $rates[$i]
    }

    # Slot 2 must not inherit 1/1 from the root configuration, even before Prepare.
    $openEditor.Invoke($menu, [object[]]::new(1))
    if ($combo.SelectedIndex -ne 0) { throw 'New game inherited the previous shiny preset' }
    $none = [Enum]::Parse($assembly.GetType('RandomOptions', $true), 'None')
    $create = $profilesType.GetMethod('Create', $flags)
    $slot = $create.Invoke($profiles, @('Classic', $none, $combo.SelectedItem, [Threading.CancellationToken]::None))
    if ($slot -ne 2) { throw 'Wrong slot for new profile' }
    Assert-ShinyDenominator (Join-Path $root 'profiles\slot-2\player.toml') 0

    # Toggle VSync in the WPF settings and prepare a slot that has its own TOML.
    $window.FindName('SettingsTab').IsChecked = $true
    foreach ($option in @('VSyncOn', 'VSyncOff', 'VSyncOn')) {
        $window.FindName($option).IsChecked = $true
        $expected = if ($option -eq 'VSyncOn') { 'true' } else { 'false' }
        $slotConfig = $prepare.Invoke($profiles, @(2))
        foreach ($file in @((Join-Path $root 'player.toml'), $slotConfig)) {
            $lines = [IO.File]::ReadAllLines($file)
            if (@($lines -match '^vsync\s*=').Count -ne 1 -or $lines -notcontains "vsync = $expected" -or $lines -notcontains 'between = true') {
                throw "Incorrect display settings after $option in $file"
            }
        }
    }
    $window.FindName('PartiesTab').IsChecked = $true

    # Load a randomized slot from the older roll-based format without running ZX.
    $random = Join-Path $root 'profiles\slot-3'
    [void][IO.Directory]::CreateDirectory($random)
    $metadata = Join-Path $random 'partie.xml'
    [IO.File]::WriteAllText($metadata, '<partie name="Wild" options="2" seed="123456" shiny_rolls="65" />')
    [IO.File]::WriteAllText((Join-Path $random 'player.toml'), "[game]`nuser = 'profiles/slot-3/user'`nshiny_rolls = 65`n")
    [IO.File]::WriteAllText((Join-Path $random 'randomized.cxi'), '')
    Open-TestProfile 3
    if ($rates[$combo.SelectedIndex] -ne 64) { throw 'Legacy rolls did not migrate to 1/64' }
    $combo.SelectedIndex = $custom
    foreach ($invalid in @('', '0', '4097', '-1', '+4', '1.5', '1e2', '12a')) {
        $inputBox.Text = $invalid
        $submitEditor.Invoke($menu, $null)
        if ($status.Visibility -ne 'Visible' -or -not $status.Text -or $window.FindName('ProfileEditor').Visibility -ne 'Visible') {
            throw "Missing validation error for denominator '$invalid'"
        }
        Assert-ShinyDenominator ($prepare.Invoke($profiles, @(3))) 64
    }

    foreach ($denominator in @(1, 4096, 123)) {
        $combo.SelectedIndex = $custom
        $inputBox.Text = "$denominator"
        $submitEditor.Invoke($menu, $null)
        Assert-ShinyDenominator ($prepare.Invoke($profiles, @(3))) $denominator
        Open-TestProfile 3
    }
    if ($combo.SelectedIndex -ne $custom -or $inputBox.Text -ne '123') { throw 'Custom 1/123 was lost' }
    $combo.SelectedIndex = 0
    $submitEditor.Invoke($menu, $null)
    Assert-ShinyDenominator ($prepare.Invoke($profiles, @(3))) 0
    $saved = ([xml][IO.File]::ReadAllText($metadata)).partie
    if ($saved.options -ne '2' -or $saved.seed -ne '123456') { throw 'Randomization changed' }
    Assert-ShinyDenominator ($prepare.Invoke($profiles, @(2))) 0
    Assert-ShinyDenominator ($prepare.Invoke($profiles, @(1))) 1
    Write-Host 'WPF launcher, 15 presets, custom rates, validation, legacy migration and profile isolation passed.'
}
finally {
    if ($window) { $window.Close() }
    if (Test-Path -LiteralPath $root) { Remove-Item -LiteralPath $root -Recurse -Force }
}
