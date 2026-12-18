# Produces a signed installer from the unsigned installer built by GitHub Actions.
#
# The binaries are extracted from the given MSI (or the zip of the GitHub artifact containing it), signed, and packaged
# again by building installer.vdproj locally. The resulting MSI is signed too, and its contents are verified.
#
# Usage: scripts\Sign-Release.ps1 <path to Quad-Views-Foveated.msi or Setup.zip>

param(
    [Parameter(Mandatory = $true)]
    [string]$Installer
)

$ErrorActionPreference = 'Stop'

$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$solution = Join-Path $root 'XR_APILAYER_MBUCCHIA_quad_views_foveated.sln'
$outputMsi = Join-Path $root 'installer\Output\Quad-Views-Foveated.msi'
$description = 'OpenXR Quad Views Foveated'
$url = 'https://github.com/mbucchia/Quad-Views-Foveated'

# The files to sign, by file name inside the MSI, and where installer.vdproj picks them up from.
$files = [ordered]@{
    'XR_APILAYER_MBUCCHIA_quad_views_foveated.dll'    = 'bin\x64\Release'
    'XR_APILAYER_MBUCCHIA_quad_views_foveated-32.dll' = 'bin\Win32\Release'
    'CustomSetup.dll'                                 = 'CustomSetup\obj\Release'
    'QuadViewsUI.exe'                                 = 'QuadViewsUI\obj\Release'
}

# Locate signtool.exe: PATH first, then the newest Windows SDK.
$signtool = (Get-Command signtool.exe -ErrorAction SilentlyContinue).Source
if (-not $signtool) {
    $signtool = Get-ChildItem "${env:ProgramFiles(x86)}\Windows Kits\10\bin\*\x64\signtool.exe" -ErrorAction SilentlyContinue |
        Sort-Object { [version]$_.Directory.Parent.Name } -ErrorAction SilentlyContinue |
        Select-Object -Last 1 -ExpandProperty FullName
}
if (-not $signtool) {
    throw 'Could not find signtool.exe'
}

# Locate devenv.com, needed to build installer.vdproj.
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$devenv = & $vswhere -latest -find 'Common7\IDE\devenv.com' | Select-Object -First 1
if (-not $devenv) {
    throw 'Could not find devenv.com'
}

function Invoke-Sign([string]$path) {
    & $signtool sign /fd sha256 /n "Matthieu Bucchianeri" /d $description /du $url /tr http://timestamp.digicert.com /td sha256 /a $path
    if ($LASTEXITCODE -ne 0) {
        throw "signtool failed for $path (exit code $LASTEXITCODE)"
    }
}

function Test-Signature([string]$path) {
    & $signtool verify /pa /q $path
    if ($LASTEXITCODE -ne 0) {
        throw "Signature verification failed for $path (exit code $LASTEXITCODE)"
    }
}

function Invoke-Build([string]$configuration, [string]$project) {
    $arguments = @($solution, '/Build', $configuration)
    if ($project) {
        $arguments += @('/Project', $project)
    }
    Write-Host "Building $configuration $project"
    & $devenv @arguments
    if ($LASTEXITCODE -ne 0) {
        throw "Build of $configuration $project failed (exit code $LASTEXITCODE)"
    }
}

# Extracts the files of an MSI (administrative install) and returns the path of each of $files inside it.
function Expand-Msi([string]$msi, [string]$destination) {
    $process = Start-Process msiexec.exe -ArgumentList @('/a', "`"$msi`"", '/qn', "TARGETDIR=`"$destination`"") -Wait -PassThru
    if ($process.ExitCode -ne 0) {
        throw "Could not extract $msi (msiexec exit code $($process.ExitCode))"
    }
    $paths = [ordered]@{}
    foreach ($name in $files.Keys) {
        $found = @(Get-ChildItem $destination -Recurse -File -Filter $name)
        if ($found.Count -ne 1) {
            throw "Expected exactly one $name in $msi, found $($found.Count)"
        }
        $paths[$name] = $found[0].FullName
    }
    $paths
}

$work = Join-Path ([System.IO.Path]::GetTempPath()) "Quad-Views-Foveated-Sign-$([guid]::NewGuid())"
New-Item -ItemType Directory $work | Out-Null
try {
    # Accept the zip of the GitHub artifact as well as the MSI itself.
    $Installer = (Resolve-Path $Installer).Path
    if ([System.IO.Path]::GetExtension($Installer) -eq '.zip') {
        Expand-Archive $Installer (Join-Path $work 'zip')
        $Installer = (Get-ChildItem (Join-Path $work 'zip') -Recurse -Filter '*.msi' | Select-Object -First 1).FullName
        if (-not $Installer) {
            throw 'No MSI found in the zip'
        }
    }

    Write-Host "Extracting $Installer"
    $extracted = Expand-Msi $Installer (Join-Path $work 'unsigned')

    # The installer is rebuilt from this tree, so it must be the version the MSI was built from.
    $versionInfo = @{}
    Get-Content (Join-Path $root 'version.info') | ForEach-Object {
        $key, $value = $_ -split '=', 2
        if ($value) {
            $versionInfo[$key.Trim()] = $value.Trim()
        }
    }
    $expectedVersion = "$($versionInfo['major']).$($versionInfo['minor']).$($versionInfo['patch'])"
    $msiVersion = (Get-Item $extracted['XR_APILAYER_MBUCCHIA_quad_views_foveated.dll']).VersionInfo.ProductVersion
    if (-not $msiVersion.StartsWith($expectedVersion)) {
        throw "The MSI contains version $msiVersion but this tree is version $expectedVersion"
    }

    foreach ($name in $files.Keys) {
        Write-Host "Signing $name"
        Invoke-Sign $extracted[$name]
        Test-Signature $extracted[$name]
    }

    # Build everything the installer depends on first, so that building the installer afterwards finds it up to date
    # and does not overwrite the signed files.
    Invoke-Build 'Release|Win32'
    Invoke-Build 'Release|x64' 'CustomSetup'
    Invoke-Build 'Release|x64' 'QuadViewsUI'

    foreach ($name in $files.Keys) {
        $destination = Join-Path (Join-Path $root $files[$name]) $name
        Copy-Item $extracted[$name] $destination -Force
        # Newer than the build outputs, so that the build sees nothing to do.
        (Get-Item $destination).LastWriteTime = Get-Date
    }

    Invoke-Build 'Release|x64' 'installer'

    Write-Host 'Signing the installer'
    Invoke-Sign $outputMsi
    Test-Signature $outputMsi

    # Make sure the signed files are the ones that were packaged.
    $packaged = Expand-Msi $outputMsi (Join-Path $work 'signed')
    foreach ($name in $files.Keys) {
        Test-Signature $packaged[$name]
        Write-Host "Verified $name"
    }

    Write-Host "Done: $outputMsi"
} finally {
    Remove-Item $work -Recurse -Force -ErrorAction SilentlyContinue
}
