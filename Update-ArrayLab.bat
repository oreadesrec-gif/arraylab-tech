@echo off
rem Downloads the latest ArrayLab build and puts it in the system VST3 folder.
rem Double-click it. Close Pyramix first: Windows locks a plugin that is in use.
rem
rem While ArrayLab is kept private on GitHub, the download needs you to be signed
rem in to GitHub. Either way works:
rem   - automatic: this file uses GitHub's own tool, GitHub CLI. The first time, it
rem     offers to install it and opens the browser for you to sign in. Once.
rem   - by hand: in your browser, download ArrayLab-VST3-Windows.zip from the
rem     releases page, leave it in the same folder as this file, and double-click
rem     this file. Nothing else to install.
setlocal
set "SELF=%~f0"
set "HERE=%~dp0"
set "DEST=%~1"
if not "%DEST%"=="" goto install

rem Writing to Program Files needs administrator rights: ask for them once.
net session >nul 2>&1
if errorlevel 1 (
    powershell -NoProfile -Command "Start-Process -FilePath $env:SELF -Verb RunAs"
    exit /b
)
set "DEST=%CommonProgramFiles%\VST3"

:install
rem The rest of this file, below the marker, is the PowerShell that does the work.
powershell -NoProfile -ExecutionPolicy Bypass -Command "$all = [IO.File]::ReadAllText($env:SELF); Invoke-Expression $all.Substring($all.IndexOf('#POWER' + 'SHELL#') + 12)"
set "RESULT=%errorlevel%"
if "%~1"=="" pause
exit /b %RESULT%

#POWERSHELL#
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
[Net.ServicePointManager]::SecurityProtocol = [Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12

$repo = 'oreadesrec-gif/arraylab-tech'
$name = 'ArrayLab-VST3-Windows.zip'
$page = 'https://github.com/' + $repo + '/releases/tag/latest'
$dest = $env:DEST
$work = Join-Path $env:TEMP 'ArrayLab-update'
$zip = Join-Path $work $name

function Find-GitHubCli {
    $found = Get-Command gh.exe -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($found) { return $found.Source }
    foreach ($folder in $env:ProgramFiles, ${env:ProgramFiles(x86)}, $env:LOCALAPPDATA) {
        if ($folder) {
            foreach ($inside in 'GitHub CLI\gh.exe', 'Programs\GitHub CLI\gh.exe') {
                $path = Join-Path $folder $inside
                if (Test-Path -LiteralPath $path) { return $path }
            }
        }
    }
    return $null
}

function Stop-Here([string[]] $why) {
    Write-Host ''
    foreach ($line in $why) { Write-Host $line -ForegroundColor Yellow }
    Write-Host ''
    Write-Host 'To install by hand instead: sign in to GitHub in your browser, open'
    Write-Host ('  ' + $page)
    Write-Host ('download ' + $name + ', leave it in the same folder as this file,')
    Write-Host 'and double-click this file again.'
    exit 1
}

try {
    New-Item -ItemType Directory -Force -Path $dest | Out-Null
    if (Test-Path -LiteralPath $work) { Remove-Item -LiteralPath $work -Recurse -Force }
    New-Item -ItemType Directory -Force -Path $work | Out-Null

    # 1. A zip downloaded by hand and left beside this file.
    $beside = @(Get-ChildItem -LiteralPath $env:HERE -Filter 'ArrayLab-VST3-Windows*.zip' -File -ErrorAction SilentlyContinue | Sort-Object LastWriteTime -Descending)
    $from = ''
    if ($beside.Count -gt 0) {
        Write-Host ('Installing from ' + $beside[0].FullName)
        Copy-Item -LiteralPath $beside[0].FullName -Destination $zip
        $from = 'beside'
    }

    # 2. The open download, which answers only while the repository is public.
    if (-not $from -and -not $env:ARRAYLAB_PRIVATE) {
        Write-Host 'Downloading the latest ArrayLab...'
        try {
            Invoke-WebRequest ('https://github.com/' + $repo + '/releases/download/latest/' + $name) -OutFile $zip -UseBasicParsing
            $from = 'open'
        } catch { }
    }

    # 3. The same download, signed in, through GitHub CLI.
    if (-not $from) {
        $gh = Find-GitHubCli
        if (-not $gh) {
            Write-Host ''
            Write-Host 'ArrayLab is kept private on GitHub, so the download needs you to be signed in.'
            Write-Host 'This goes through GitHub''s own tool, GitHub CLI, which is not on this computer yet.'
            if (Get-Command winget.exe -ErrorAction SilentlyContinue) {
                Read-Host 'Press Enter to install GitHub CLI now (needed once), or close this window to stop' | Out-Null
                # Native tools report progress on the error stream: judge them by what they leave behind.
                $ErrorActionPreference = 'Continue'
                winget.exe install --id GitHub.cli --exact --source winget --accept-source-agreements --accept-package-agreements
                $ErrorActionPreference = 'Stop'
                $gh = Find-GitHubCli
            }
            if (-not $gh) { Stop-Here 'GitHub CLI could not be installed from here.', 'You can install it from https://cli.github.com and run this file again.' }
        }

        $ErrorActionPreference = 'Continue'
        $signedIn = [bool] $env:GH_TOKEN
        if (-not $signedIn) {
            & $gh auth status --hostname github.com 2>&1 | Out-Null
            $signedIn = ($LASTEXITCODE -eq 0)
        }
        if (-not $signedIn) {
            Write-Host ''
            Write-Host 'Sign in to GitHub (needed once). A code appears below: copy it, press Enter,'
            Write-Host 'and paste it in the browser page that opens, signed in as the owner of ArrayLab.'
            & $gh auth login --hostname github.com --git-protocol https --web
            $signedIn = ($LASTEXITCODE -eq 0)
        }
        $got = $false
        if ($signedIn) {
            Write-Host 'Downloading the latest ArrayLab...'
            & $gh release download latest --repo $repo --pattern $name --dir $work --clobber
            $got = ($LASTEXITCODE -eq 0) -and (Test-Path -LiteralPath $zip)
        }
        $ErrorActionPreference = 'Stop'
        if (-not $signedIn) { Stop-Here 'Signing in to GitHub did not complete.' }
        if (-not $got) { Stop-Here 'GitHub did not hand over the download.', 'Check the internet connection, and that the GitHub account signed in on this computer is the one that owns ArrayLab.' }
        $from = 'signed in'
    }

    foreach ($old in 'ArrayLab.vst3', 'ArrayLab Probe.vst3') {
        $path = Join-Path $dest $old
        if (Test-Path -LiteralPath $path) { Remove-Item -LiteralPath $path -Recurse -Force }
    }
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    [System.IO.Compression.ZipFile]::ExtractToDirectory($zip, $dest)
    Remove-Item -LiteralPath $work -Recurse -Force
    if ($from -eq 'beside') {
        # Used up: the next version needs a fresh download.
        foreach ($used in $beside) { Remove-Item -LiteralPath $used.FullName -Force }
    }
    Write-Host ('ArrayLab installed in ' + $dest)
    exit 0
} catch {
    Write-Host ''
    Write-Host ('Installation failed: ' + $_.Exception.Message) -ForegroundColor Yellow
    Write-Host 'If Pyramix is open, close it and try again.'
    exit 1
}
