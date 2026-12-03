function Find-SheetFitUpdate($Release, [version]$CurrentVersion) {
    if (!$Release -or $Release.draft -or $Release.prerelease -or
        $Release.tag_name -cnotmatch '^v[0-9]{1,5}\.[0-9]{1,5}(\.[0-9]{1,5})?$') { return }
    $tag = $Release.tag_name
    if ([version]$tag.Substring(1) -le $CurrentVersion) { return }
    foreach ($name in @('SheetFit.exe', 'SheetFit_Router.exe')) {
        $url = "https://github.com/samuellab334/SheetFit/releases/download/$tag/$name"
        $assets = @($Release.assets | Where-Object {
            $_.name -ceq $name -and $_.state -ceq 'uploaded' -and
            $_.browser_download_url -ceq $url -and $_.digest -match '^sha256:[0-9a-f]{64}$' -and
            $_.size -ge 4096 -and $_.size -le 16777216
        })
        if ($assets.Count -eq 1) { return $assets[0] }
    }
}

function Confirm-SheetFitUpdate($Tag) {
    $shell = New-Object -ComObject WScript.Shell
    $version = $Tag.Substring(1)
    $message = "SheetFit $version is available. Save any work before choosing Yes. SheetFit will download the update, close, install it, and reopen automatically."
    # Yes/No, question icon, No selected by default, and request foreground.
    return ($shell.Popup($message, 60, 'SheetFit Update', 0x10124) -eq 6)
}

function Test-SheetFitDownload($Stage, $Asset) {
    return ((Get-Item -LiteralPath $Stage).Length -eq $Asset.size -and
        (Get-FileHash -LiteralPath $Stage).Hash -ieq $Asset.digest.Substring(7))
}

function Install-SheetFitUpdate($Target, $Stage, $Backup, $Asset, $OriginalHash) {
    if (!(Test-SheetFitDownload $Stage $Asset)) { return $false }
    if ((Get-FileHash -LiteralPath $Target).Hash -ine $OriginalHash) { return $false }
    [IO.File]::Replace($Stage, $Target, $Backup, $false)
    try { Remove-Item -LiteralPath $Backup -ErrorAction Stop } catch {}
    return $true
}

function Update-SheetFit($Target, [int]$ParentId, [version]$CurrentVersion) {
    $ErrorActionPreference = 'Stop'
    $ProgressPreference = 'SilentlyContinue'
    $lock = $null
    $stage = $null
    $backup = $null
    $parent = $null
    try {
        $parent = [Diagnostics.Process]::GetProcessById($ParentId)
        $null = $parent.Handle
        $headers = @{ Accept = 'application/vnd.github+json'; 'User-Agent' = 'SheetFit-Router' }
        $release = Invoke-RestMethod -Uri 'https://api.github.com/repos/samuellab334/SheetFit/releases/latest' `
            -UseBasicParsing -Headers $headers -TimeoutSec 8 -MaximumRedirection 0
        $asset = Find-SheetFitUpdate $release $CurrentVersion
        if (!$asset) { return }
        $lock = [IO.File]::Open("$Target.update.lock", 'OpenOrCreate', 'ReadWrite', 'None')
        if ($parent.HasExited -or !(Confirm-SheetFitUpdate $release.tag_name) -or $parent.HasExited) { return }
        $originalHash = (Get-FileHash -LiteralPath $Target).Hash
        $id = [guid]::NewGuid().ToString('N')
        $stage = "$Target.$id.download"
        $backup = "$Target.$id.previous"
        Invoke-WebRequest -Uri $asset.browser_download_url -UseBasicParsing -TimeoutSec 15 `
            -MaximumRedirection 3 -OutFile $stage
        if (!(Test-SheetFitDownload $stage $asset)) { return }
        if (!$parent.HasExited) {
            $parent.Refresh()
            if (!$parent.CloseMainWindow() -and !$parent.HasExited) { return }
            if (!$parent.WaitForExit(15000)) { return }
        }
        if (Install-SheetFitUpdate $Target $stage $backup $asset $originalHash) {
            $lock.Dispose()
            $lock = $null
            Start-Process -FilePath $Target -WorkingDirectory (Split-Path -LiteralPath $Target)
        }
    } catch {
        # An unavailable feed, unwritable folder or failed verification leaves the app usable.
    } finally {
        if ($stage) { Remove-Item -LiteralPath $stage -ErrorAction SilentlyContinue }
        if ($backup -and (Test-Path -LiteralPath $backup) -and !(Test-Path -LiteralPath $Target)) {
            try { [IO.File]::Move($backup, $Target) } catch {}
        }
        if ($lock) { $lock.Dispose() }
        if ($parent) { $parent.Dispose() }
    }
}
