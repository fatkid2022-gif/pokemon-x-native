[CmdletBinding()]
param(
    [string]$Rom,
    [string]$Compiler
)

$ErrorActionPreference = 'Stop'
if (-not $Rom) {
    Add-Type -AssemblyName System.Windows.Forms
    $dialog = New-Object System.Windows.Forms.OpenFileDialog
    try {
        $dialog.Title = 'Select your decrypted Pokemon X dump'
        $dialog.Filter = 'Nintendo 3DS (*.3ds;*.cxi)|*.3ds;*.cxi'
        if ($dialog.ShowDialog() -ne [System.Windows.Forms.DialogResult]::OK) { return }
        $Rom = $dialog.FileName
    } finally {
        $dialog.Dispose()
    }
}
$dump = Get-Item -LiteralPath $Rom
if ($dump.PSIsContainer -or $dump.Extension -notin '.3ds', '.cxi') {
    throw 'Select a decrypted Pokemon X dump in .3ds or .cxi format.'
}

$previousCompiler = $env:CC
if ($Compiler) {
    $env:CC = (Get-Item -LiteralPath $Compiler).FullName
} elseif (-not $env:CC -and -not (Get-Command clang.exe,gcc.exe -ErrorAction SilentlyContinue)) {
    throw 'Install Clang or use -Compiler with the full path to clang.exe. See Install.txt.'
}

Push-Location -LiteralPath $PSScriptRoot
try {
    $built = & (Join-Path $PSScriptRoot '3dsrecomp.exe') build $dump.FullName $PSScriptRoot |
        ForEach-Object {
            Write-Host $_
            if ($_ -cmatch '^built (.+) in \S+$') { $Matches[1] }
        }
    if ($LASTEXITCODE -ne 0) { throw "3dsrecomp failed ($LASTEXITCODE)." }
    if (-not $built -or [IO.Path]::GetFileName($built) -ne '0004000000055D00.dll' -or
        -not (Test-Path -LiteralPath $built -PathType Leaf)) {
        throw 'The compilation did not produce the Pokemon X library.'
    }
    $gamePath = $dump.FullName.Replace('\', '/')
    $config = @(
        '[game]'
        ('game = "' + $gamePath + '"')
        'library = "0004000000055D00.dll"'
        'user = "user"'
        ''
        '[video]'
        'layout = "side"'
        'resolution = "1920x1080"'
        'between = true'
        'vsync = true'
    ) -join "`n"
    [IO.File]::WriteAllText((Join-Path $PSScriptRoot 'player.toml'), $config + "`n")
    Write-Host 'Preparation complete. Open Pokemon X.exe.'
} finally {
    $env:CC = $previousCompiler
    Pop-Location
}
