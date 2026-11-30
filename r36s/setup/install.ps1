# Windows twin of install.sh (D-47), same rules: adds our lines to the vendor menu's files on this SD card, or
# takes exactly those lines out again (-Remove). Started by install.cmd / uninstall.cmd. Windows PowerShell 5.1+.
param([switch]$Remove)
$ErrorActionPreference = 'Stop'
$latin1 = [Text.Encoding]::GetEncoding(28591)   # one char per byte: every byte (BOM, CRLF, UTF-8) survives
$bomText = $latin1.GetString([byte[]](0xEF, 0xBB, 0xBF))
$card = Split-Path $PSScriptRoot -Parent
if (-not (Test-Path (Join-Path $card 'cubegm/cores'))) {
    Write-Host "c93-setup: $card has no cubegm\cores; is c93-setup in the card's root?"; exit 1
}

function Read-Lines($path) {
    $text = $latin1.GetString([IO.File]::ReadAllBytes($path))
    if ($text -eq '') { return , [string[]]@() }
    $lines = $text.Split("`n")
    if ($text.EndsWith("`n")) { $lines = $lines[0..($lines.Count - 2)] }
    return , [string[]]$lines
}
function Key($s) {
    $s = $s -replace '\r$', ''
    if ($s.StartsWith($bomText)) { $s = $s.Substring(3) }
    return $s
}
function Out-Line($s) {   # the BOM stays at the top
    if ($script:pendingBom) { [void]$script:sb.Append($bomText); $script:pendingBom = $false }
    [void]$script:sb.Append($s).Append("`n")
}

$addRoot = Join-Path $PSScriptRoot 'add'
foreach ($f in Get-ChildItem $addRoot -Recurse -File) {
    if ($f.Name.StartsWith('._')) { continue }   # macOS litter on FAT cards
    $rel = $f.FullName.Substring($addRoot.Length + 1)
    $target = Join-Path $card $rel
    $script:pendingBom = $false
    if (-not (Test-Path $target)) {
        if ($Remove) { continue }
        New-Item -ItemType Directory -Force (Split-Path $target -Parent) | Out-Null
        [IO.File]::WriteAllBytes($target, [byte[]]@())
        $script:pendingBom = $rel.EndsWith('.csv')   # the menu's CSVs start with a BOM
    }
    $a = Read-Lines $f.FullName
    $t = Read-Lines $target
    $ak = [string[]]@($a | ForEach-Object { Key $_ } | Where-Object { $_ -ne '' })
    $have = New-Object 'Collections.Generic.HashSet[string]'
    foreach ($l in $t) { [void]$have.Add((Key $l)) }
    $script:sb = New-Object Text.StringBuilder
    $block = $f.Name -eq 'config.xml'   # config.xml takes its <core> block whole

    if (-not $Remove) {
        foreach ($l in $t) { Out-Line $l }
        if ($block) {
            if (@($ak | Where-Object { -not $have.Contains($_) }).Count) { foreach ($l in $a) { Out-Line $l } }
        } else {
            foreach ($l in $a) { $k = Key $l; if ($k -ne '' -and $have.Add($k)) { Out-Line $l } }
        }
    } else {
        if ($t.Count -and $t[0].StartsWith($bomText)) { $t[0] = $t[0].Substring(3); $script:pendingBom = $true }
        if ($block) {   # find our block, then drop it and the blank line before it
            $n = $ak.Count; $s = -1
            for ($i = 0; $s -lt 0 -and $i + $n -le $t.Count; $i++) {
                $j = 0
                while ($j -lt $n -and (Key ($t[$i + $j])) -ceq $ak[$j]) { $j++ }
                if ($j -eq $n) { $s = $i }
            }
            $from = $s
            if ($s -gt 0 -and (Key ($t[$s - 1])) -eq '' -and (Key ($a[0])) -eq '') { $from = $s - 1 }
            for ($i = 0; $i -lt $t.Count; $i++) { if ($s -lt 0 -or $i -lt $from -or $i -ge $s + $n) { Out-Line $t[$i] } }
        } else {
            $ours = New-Object 'Collections.Generic.HashSet[string]' (, $ak)
            foreach ($l in $t) { if (-not $ours.Contains((Key $l))) { Out-Line $l } }
        }
    }

    $new = $latin1.GetBytes($script:sb.ToString())
    $old = [IO.File]::ReadAllBytes($target)
    $name = $rel -replace '\\', '/'
    if ([Convert]::ToBase64String($new) -ceq [Convert]::ToBase64String($old)) { Write-Host "c93-setup: $name unchanged" }
    else {
        [IO.File]::WriteAllBytes($target, $new)
        Write-Host ("c93-setup: $name " + $(if ($Remove) { 'removed' } else { 'updated' }))
    }
}
Write-Host ("c93-setup: done (" + $(if ($Remove) { 'remove' } else { 'add' }) + "). Eject the card safely, then restart the console.")
