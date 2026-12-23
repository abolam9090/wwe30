param([ValidateSet('Build','Install','Restore','Check')][string]$Action='Build',[string]$GamePath,[string]$SourcePath)
$ErrorActionPreference='Stop'
Set-StrictMode -Version Latest
$commit='5b9a020887d7c743b1bec803adb1c30417211948'
$stock='89BF0289F89FDD17E1C99B0F376BF92E5E5A050E6CED2D811F7F4D8A5927DB14'
$editions=@{
    Steam=@('CA2E08CD59BF0D4729CFB1D969E1DCD791C3F65F865D9731CB50E2B98C81144F','6A43DCB1BB045B173A6D52AB3E1DE4895CDF6B1246F23EEE73EA874951F16EDA')
    GOG=@('F6AB367F757E6EE76695BC0D3E26957FB4E0A72A6E29F69CB3BC90EFD35123EC','E409166C7D70C40A561412057E48F16979F37CBF20FA18977D9DB00DE0127A8B')
}
function Assert-Plain([string]$p){
    if((Get-Item -LiteralPath $p -Force).Attributes -band [IO.FileAttributes]::ReparsePoint){throw "Use a direct local path. Link found at $p"}
}
function Get-Digest([string]$p){
    Assert-Plain $p
    return (Get-FileHash -LiteralPath $p -Algorithm SHA256).Hash
}
function Confirm-Digest([string]$p,[string]$h){
    if((Get-Digest $p) -ne $h){throw "Unexpected file version at $p"}
}
function Confirm-Closed {
    if(Get-Process -Name 'ResidentEvil3','RE3_MERCE','4249120_Launcher','RE3Launcher' -ErrorAction SilentlyContinue){throw 'Close RE3, Mercenaries and the RE3 launcher first.'}
}
function Get-Edition([string]$main,[string]$merc){
    foreach($k in $editions.Keys){
        if($editions[$k][0] -eq $main -and $editions[$k][1] -eq $merc){return $k}
    }
    throw 'Use English Steam or English GOG hotfix4. Check both game EXEs.'
}
function Split-MsvcLongHlslLiterals([string]$Path) {
    # Affected MSVC toolsets report C2026 when one source literal exceeds
    # 16,380 single-byte characters. Split verified upstream HLSL raw strings into adjacent
    # raw-string tokens. C++ concatenates adjacent literals, preserving every
    # shader byte and the runtime source exactly.
    $utf8 = [Text.UTF8Encoding]::new($false, $true)
    $source = [IO.File]::ReadAllText($Path, $utf8)
    $pattern = [regex]::new('R"HLSL\((.*?)\)HLSL"', [Text.RegularExpressions.RegexOptions]::Singleline)
    $matches = $pattern.Matches($source)
    if ($matches.Count -lt 2) { throw 'Expected the two pinned 3DD HLSL source literals in model_gpu.h.' }

    $builder = [Text.StringBuilder]::new()
    $cursor = 0
    $splitCount = 0
    foreach ($match in $matches) {
        [void]$builder.Append($source.Substring($cursor, $match.Index - $cursor))
        $body = $match.Groups[1].Value
        if ($utf8.GetByteCount($body) -gt 12000) {
            $parts = [Collections.Generic.List[string]]::new()
            $chunk = [Text.StringBuilder]::new()
            $chunkBytes = 0
            foreach ($line in [regex]::Split($body, '(?<=\n)')) {
                $lineBytes = $utf8.GetByteCount($line)
                if ($lineBytes -gt 12000) { throw 'A single HLSL line exceeds the safe MSVC literal chunk size.' }
                if ($chunk.Length -gt 0 -and ($chunkBytes + $lineBytes) -gt 12000) {
                    $parts.Add($chunk.ToString())
                    [void]$chunk.Clear()
                    $chunkBytes = 0
                }
                [void]$chunk.Append($line)
                $chunkBytes += $lineBytes
            }
            if ($chunk.Length -gt 0) { $parts.Add($chunk.ToString()) }
            if (($parts -join '') -cne $body) { throw 'HLSL split verification failed; source text would change.' }

            for ($i = 0; $i -lt $parts.Count; $i++) {
                if ($i -gt 0) { [void]$builder.Append([Environment]::NewLine) }
                [void]$builder.Append('R"HLSL(')
                [void]$builder.Append($parts[$i])
                [void]$builder.Append(')HLSL"')
            }
            $splitCount++
        } else {
            [void]$builder.Append($match.Value)
        }
        $cursor = $match.Index + $match.Length
    }
    [void]$builder.Append($source.Substring($cursor))
    if ($splitCount -eq 0) { throw 'No oversized HLSL literals were found; refusing an unexpected source layout.' }

    [IO.File]::WriteAllText($Path, $builder.ToString(), $utf8)
    Write-Host "MSVC C2026 compatibility: split $splitCount oversized HLSL literal(s) into adjacent chunks; shader text preserved."
}

$local=Join-Path $PSScriptRoot 'LocalBuild'
if($Action -eq 'Build'){
    . "$PSScriptRoot\Integration.ps1"
    $vswhere=Join-Path ([Environment]::GetFolderPath('ProgramFilesX86')) 'Microsoft Visual Studio\Installer\vswhere.exe'
    if(!(Test-Path -LiteralPath $vswhere) -or !(& $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath)){
        throw 'Install Visual Studio Build Tools with Desktop development with C++ and a Windows SDK first.'
    }
    $id=[guid]::NewGuid().ToString('N')
    $temp=Join-Path ([IO.Path]::GetTempPath()) "AimWalk-$id"
    $null=[IO.Directory]::CreateDirectory("$temp\work\src")
    if(!$SourcePath){
        $url="https://codeload.github.com/Suneater101/re3dd/zip/$commit"
        Write-Host "Downloading the 3DD 1.60 source from $url"
        Invoke-WebRequest -Uri $url -OutFile "$temp\source.zip" -UseBasicParsing -TimeoutSec 120
        Expand-Archive -LiteralPath "$temp\source.zip" -DestinationPath "$temp\unpacked"
        $SourcePath="$temp\unpacked\re3dd-$commit"
    }
    $SourcePath=(Resolve-Path -LiteralPath $SourcePath).Path
    $list=@(Get-Content -LiteralPath "$PSScriptRoot\source.sha256")
    if($list.Count -ne 79){throw 'Incomplete upstream checksum list.'}
    foreach($line in $list){
        if($line -notmatch '^([A-Fa-f0-9]{64}) ([A-Za-z0-9_][A-Za-z0-9_.-]+)$'){throw 'Invalid checksum entry.'}
        $file=$Matches[2];$expected=$Matches[1]
        [IO.File]::Copy("$SourcePath\src\$file","$temp\work\src\$file",$false)
        Confirm-Digest "$temp\work\src\$file" $expected
    }
    [IO.File]::Copy("$SourcePath\build.cmd","$temp\work\build.cmd",$false)
    Confirm-Digest "$temp\work\build.cmd" '94D884DF8544188A388E82F09EF16F6F4379A38F4C067B12E23CE8F64DEE4653'
    Split-MsvcLongHlslLiterals "$temp\work\src\model_gpu.h"
    Add-AimWalk "$temp\work\src"
    Write-Host 'Verified 79 upstream source files and the build script. Compiling AimWalk...'
    Push-Location -LiteralPath "$temp\work"
    try {
        & .\build.cmd
        if($LASTEXITCODE){throw "Build failed. See $temp\work"}
    } finally {Pop-Location}
    $built="$temp\work\build\d3d9.dll"
    # Recreate the user's ReShade32.dll loader shim on the freshly compiled
    # 3DD/AimWalk DLL. The helper validates PE32/x86, Direct3DCreate9 export,
    # LoadLibraryA import, .rsh section, and the jump to the original entrypoint.
    $python=(Get-Command python -ErrorAction Stop).Source
    & $python "$PSScriptRoot\Add-ReShadeShim.py" $built
    if($LASTEXITCODE -ne 0){throw 'ReShade32.dll loader shim creation failed.'}
    $bytes=[IO.File]::ReadAllBytes($built)
    $peOffset=[BitConverter]::ToInt32($bytes,60)
    $ascii=[Text.Encoding]::ASCII.GetString($bytes)
    if($bytes.Length -lt 1000000 -or $peOffset -lt 0 -or $peOffset+6 -gt $bytes.Length -or
       [BitConverter]::ToUInt16($bytes,$peOffset+4) -ne 332 -or
       !$ascii.Contains('AIM_WALK ready 1.4 Actions:') -or
       !$ascii.Contains('ReShade32.dll') -or !$ascii.Contains('.rsh')){
        throw 'Unexpected output: expected an x86 AimWalk Actions DLL with the ReShade32 loader.'
    }
    $null=[IO.Directory]::CreateDirectory($local)
    Assert-Plain $local
    $hash=Get-Digest $built
    if(!(Test-Path -LiteralPath "$local\$hash.dll")){[IO.File]::Copy($built,"$local\$hash.dll",$false)}
    Confirm-Digest "$local\$hash.dll" $hash
    $record="$local\current.txt"
    if(Test-Path -LiteralPath $record){Assert-Plain $record}
    Set-Content -LiteralPath $record -Value $hash -Encoding ascii
    Write-Host "Built and verified $local\$hash.dll"
    Write-Host 'No game files changed. Use Install next. Keep LocalBuild private.'
    return
}
if(!$GamePath){
    Add-Type -AssemblyName System.Windows.Forms
    $picker=New-Object System.Windows.Forms.OpenFileDialog
    $picker.Title='Select the English ResidentEvil3.exe in your 3DD 1.60 game folder'
    $picker.Filter='Resident Evil 3 (1999)|ResidentEvil3.exe'
    $picker.FileName='ResidentEvil3.exe'
    try {
        if($picker.ShowDialog() -ne 'OK'){return}
        $GamePath=Split-Path -Parent $picker.FileName
    }finally{$picker.Dispose()}
}
$game=(Resolve-Path -LiteralPath $GamePath).Path
if(!(Test-Path -LiteralPath "$game\ResidentEvil3.exe") -and (Test-Path -LiteralPath "$game\english\ResidentEvil3.exe")){$game=Join-Path $game 'english'}
Assert-Plain $game
$dll="$game\d3d9.dll"
$backup="$game\d3d9.dll.before-AimWalk-1.4"
$receipt="$game\AimWalk-1.4.sha256"
$originalReceipt="$game\AimWalk-1.4-original.sha256"
$current=Get-Digest $dll
$nonStockRenderer=($current -ne $stock)
$installed=$false
$originalHash=$stock
if(Test-Path -LiteralPath $receipt){
    Assert-Plain $receipt
    $installed=((Get-Content -LiteralPath $receipt -Raw).Trim() -eq $current -and $current -ne $stock)
}
if($installed -and (Test-Path -LiteralPath $originalReceipt)){
    Assert-Plain $originalReceipt
    $originalHash=(Get-Content -LiteralPath $originalReceipt -Raw).Trim()
    if($originalHash -notmatch '^[A-Fa-f0-9]{64}$'){throw 'Invalid original-renderer receipt. Preserve your backup.'}
}
if($Action -eq 'Restore'){
    if($current -eq $stock -and !$installed){Write-Host 'Stock 3DD 1.60 already active.';return}
    if(!$installed){throw 'The renderer has changed since installation. No automatic restore.'}
    Confirm-Digest $backup $originalHash
    $source=$backup;$wanted=$originalHash
}else{
    $edition=Get-Edition (Get-Digest "$game\ResidentEvil3.exe") (Get-Digest "$game\RE3_MERCE.exe")
    Confirm-Digest "$game\ddraw.dll" '0058B1EDDA05C709702D0CB5346EB866F34FF780DB52EAE27C5495A20C0CA1B9'
    if($installed){Confirm-Digest $backup $originalHash;Write-Host "AimWalk 1.4 already active on $edition. Original renderer backup verified.";return}
    if($nonStockRenderer){
        Write-Warning 'The current d3d9.dll is not the stock 3DD 1.60 renderer. Installing will replace it and may disable features or make the game fail to start. A byte-for-byte backup will be saved, and Restore will put that exact file back.'
    }
    foreach($file in 'pack','model-pack\jill-standard\model.r3mesh','model-pack\carlos-player\model.r3mesh','pilot.ini'){Assert-Plain "$game\$file"}
    $ini=Get-Content -LiteralPath "$game\pilot.ini" -Raw
    if($ini -notmatch '(?im)^\s*models\s*=\s*1\s*$' -or $ini -match '(?im)^\s*((enabled|aim_walk)\s*=\s*0|model_parity\s*=\s*1)\s*$'){throw 'Enable HD models, remastered mode and aim walking in pilot.ini.'}
    Write-Host "$edition English game and 3DD support files verified at $game"
    if($nonStockRenderer){Write-Host 'Non-stock d3d9.dll detected. The installer will require explicit confirmation before replacement.'}
    if(!(Test-Path -LiteralPath "$game\ReShade32.dll" -PathType Leaf)){Write-Warning 'ReShade32.dll was not found beside the game EXE. AimWalk will still build, but ReShade will not load until that file is restored beside d3d9.dll.'}
    if($Action -eq 'Check'){return}
    if($nonStockRenderer){
        $answer=Read-Host 'To replace this renderer anyway, type REPLACE (anything else cancels)'
        if($answer -cne 'REPLACE'){throw 'Installation cancelled. Your existing renderer was not changed.'}
    }
    if((Test-Path -LiteralPath $backup) -or (Test-Path -LiteralPath $receipt) -or (Test-Path -LiteralPath $originalReceipt)){throw 'A backup or receipt already exists. Keep it safe and check the game folder.'}
    $wanted=(Get-Content -LiteralPath "$local\current.txt" -Raw).Trim()
    if($wanted -notmatch '^[a-f0-9]{64}$' -or $wanted -eq $stock){throw 'Build AimWalk first.'}
    $source="$local\$wanted.dll"
}

Confirm-Closed
$id=[guid]::NewGuid().ToString('N')
$stage="$game\AimWalk-$id.tmp"
$archive=if($installed){"$game\AimWalk-$id.removed"}else{$backup}
[IO.File]::Copy($source,$stage,$false)
$replaced=$false
try{
    Confirm-Digest $stage $wanted
    Confirm-Digest $dll $current
    Confirm-Closed
    if(Test-Path -LiteralPath $archive){throw 'Backup path already occupied.'}
    [IO.File]::Replace($stage,$dll,$archive)
    $replaced=$true
    Confirm-Digest $dll $wanted
    Confirm-Digest $archive $current
    if(!$installed){
        [IO.File]::WriteAllText($receipt,$wanted,[Text.Encoding]::ASCII)
        [IO.File]::WriteAllText($originalReceipt,$current,[Text.Encoding]::ASCII)
    }
}catch{
    if($replaced){[IO.File]::Replace($archive,$dll,$stage);Confirm-Digest $dll $current}
    if(!$installed){
        if(Test-Path -LiteralPath $receipt){Remove-Item -LiteralPath $receipt}
        if(Test-Path -LiteralPath $originalReceipt){Remove-Item -LiteralPath $originalReceipt}
    }
    throw
}finally{
    if((Test-Path -LiteralPath $stage) -and (Get-Digest $stage) -eq $wanted){Remove-Item -LiteralPath $stage}
}
if($installed){
    Confirm-Digest $backup $originalHash
    Remove-Item -LiteralPath $receipt
    if(Test-Path -LiteralPath $originalReceipt){Remove-Item -LiteralPath $originalReceipt}
    Remove-Item -LiteralPath $backup
    Write-Host "Restored stock 3DD 1.60. Removed AimWalk saved at $archive"
}else{
    Write-Host "Installed AimWalk 1.4. Backup at $backup"
}
