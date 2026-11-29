$ErrorActionPreference = "Stop"

$Repo = "RohanGoparaju028/CommonML"
$Prefix = if ($env:PREFIX) { $env:PREFIX } else { Join-Path $env:USERPROFILE ".local" }
$BinDir = Join-Path $Prefix "bin"
$ShareDir = Join-Path $Prefix "share\commonml"

$Work = Join-Path $env:TEMP ("commonml-install-" + [guid]::NewGuid().ToString("N"))
New-Item -ItemType Directory -Force -Path $Work | Out-Null

try {
    $ZipPath = Join-Path $Work "commonml.zip"
    $Url = "https://github.com/$Repo/releases/latest/download/commonml-windows-latest.zip"
    try {
        Write-Host "Downloading CommonML from $Url ..."
        Invoke-WebRequest -Uri $Url -OutFile $ZipPath -UseBasicParsing
        Expand-Archive -Path $ZipPath -DestinationPath $Work -Force
        New-Item -ItemType Directory -Force -Path $BinDir, $ShareDir | Out-Null
        Copy-Item -Force (Join-Path $Work "commonml\bin\cml.exe") (Join-Path $BinDir "cml.exe")
        Copy-Item -Recurse -Force (Join-Path $Work "commonml\share\commonml\*") $ShareDir
        Write-Host "Installed cml.exe to $BinDir\cml.exe"
    } catch {
        Write-Host "Prebuilt release archive unavailable; bootstrapping from main..."
        $SrcDir = Join-Path $Work "src"
        git clone --depth 1 "https://github.com/$Repo.git" $SrcDir
        $env:PREFIX = $Prefix
        cmd /c (Join-Path $SrcDir "install.cmd")
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    }

    $UserPath = [Environment]::GetEnvironmentVariable("Path", "User")
    if (-not $UserPath -or ($UserPath -split ";" | Where-Object { $_ -eq $BinDir }).Count -eq 0) {
        $NewPath = if ($UserPath) { "$UserPath;$BinDir" } else { $BinDir }
        [Environment]::SetEnvironmentVariable("Path", $NewPath, "User")
        $env:Path = "$env:Path;$BinDir"
        Write-Host "Added $BinDir to your User PATH."
    }
    Write-Host "Ready: run 'cml new my_app' from any directory."
} finally {
    Remove-Item -Recurse -Force -ErrorAction SilentlyContinue $Work
}
