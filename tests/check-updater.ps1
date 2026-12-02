# Runs Update-ArrayLab.bat each way it can get the plugin, against the build published
# on GitHub, and checks that each one installs it. Needs gh, GH_TOKEN and GITHUB_REPOSITORY.
$ErrorActionPreference = 'Stop'

# A space in every path on purpose: a user folder often has one.
$root = Join-Path $env:RUNNER_TEMP ('updater check ' + [guid]::NewGuid().ToString('N').Substring(0, 6))
$tool = Join-Path $root 'tool'
New-Item -ItemType Directory -Force -Path $tool | Out-Null
Copy-Item (Join-Path $PSScriptRoot '..\Update-ArrayLab.bat') $tool
$bat = Join-Path $tool 'Update-ArrayLab.bat'

function Install-With([string] $label, [string] $folder) {
    $dest = Join-Path $root $folder
    & $bat $dest | Out-Host
    if ($LASTEXITCODE -ne 0) { throw ($label + ': the updater failed') }
    if (-not (Test-Path (Join-Path $dest 'ArrayLab.vst3\Contents'))) { throw ($label + ': the plugin was not installed') }
    Write-Host ('PASS  ' + $label)
}

# As a user gets it: openly while the repository is public, signed in once it is private.
Remove-Item Env:ARRAYLAB_PRIVATE -ErrorAction SilentlyContinue
Install-With 'finding its own way' 'own way'

# The signed-in route a private repository needs, whatever the repository is today.
$env:ARRAYLAB_PRIVATE = '1'
Install-With 'signed in to GitHub' 'signed in'

# By hand: a zip left beside the file, named as a browser names a second download.
# It must be installed, then removed so that it is not installed again later.
gh release download latest --repo $env:GITHUB_REPOSITORY --pattern ArrayLab-VST3-Windows.zip --dir $root
if ($LASTEXITCODE -ne 0) { throw 'could not fetch the published build' }
$left = Join-Path $tool 'ArrayLab-VST3-Windows (1).zip'
Move-Item (Join-Path $root 'ArrayLab-VST3-Windows.zip') $left
Install-With 'zip left beside it' 'by hand'
if (Test-Path -LiteralPath $left) { throw 'zip left beside it: the zip was not removed after installing' }
Remove-Item Env:ARRAYLAB_PRIVATE

Remove-Item -LiteralPath $root -Recurse -Force
Write-Host 'The updater installs the plugin all three ways.'
