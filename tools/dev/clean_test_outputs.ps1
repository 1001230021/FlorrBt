# Preview by default. Only old fixture directories are eligible, never game saves.
[CmdletBinding(SupportsShouldProcess)]
param(
    [ValidateRange(1, 3650)][int]$OlderThanDays = 7,
    [switch]$IncludeFailed,
    [switch]$Apply
)
$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '../..')).Path
$artifacts = Join-Path $repo 'artifacts'
if (!(Test-Path -LiteralPath $artifacts)) { return }
if ((Get-Item -LiteralPath $artifacts -Force).Attributes -band [IO.FileAttributes]::ReparsePoint) {
    throw 'Refusing to clean a linked artifacts directory'
}
$roots = @($artifacts)
if ($IncludeFailed) { $roots += Join-Path $artifacts 'test-runs' }
$cutoff = (Get-Date).AddDays(-$OlderThanDays)
foreach ($root in $roots) {
    if (!(Test-Path -LiteralPath $root)) { continue }
    if ((Get-Item -LiteralPath $root -Force).Attributes -band [IO.FileAttributes]::ReparsePoint) {
        throw "Linked directory: $root"
    }
    $suffix = if ($root -eq $artifacts) { '\d+$' } else { '\d+-\d+$' }
    $pattern = '^(account-transactions|character-lifecycle|runtime-repairs)-' + $suffix
    foreach ($entry in Get-ChildItem -Directory -LiteralPath $root -Force) {
        if ($entry.Name -notmatch $pattern -or $entry.LastWriteTime -ge $cutoff) { continue }
        if ($entry.Attributes -band [IO.FileAttributes]::ReparsePoint) { continue }
        $path = (Resolve-Path -LiteralPath $entry.FullName).Path
        if ($path -ne (Join-Path $root $entry.Name)) { throw "Unexpected target: $path" }
        $items = Get-ChildItem -LiteralPath $path -Force -Recurse
        if ($items | Where-Object {
            $_.Attributes -band [IO.FileAttributes]::ReparsePoint -or $_.LastWriteTime -ge $cutoff -or
            (!$_.PSIsContainer -and $_.Extension -notin '.json', '.tmj', '.tmp', '.0')
        }) { continue }
        Write-Output $path
        if ($Apply -and $PSCmdlet.ShouldProcess($path, 'Send test fixture to Recycle Bin')) {
            if (!$IsWindows) { throw 'Recycle Bin cleanup requires PowerShell 7 on Windows' }
            [Microsoft.VisualBasic.FileIO.FileSystem]::DeleteDirectory(
                $path, [Microsoft.VisualBasic.FileIO.UIOption]::OnlyErrorDialogs,
                [Microsoft.VisualBasic.FileIO.RecycleOption]::SendToRecycleBin,
                [Microsoft.VisualBasic.FileIO.UICancelOption]::ThrowException)
        }
    }
}
