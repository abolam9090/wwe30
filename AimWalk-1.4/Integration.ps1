$ErrorActionPreference='Stop'
Set-StrictMode -Version Latest
function Add-AimWalk([string]$src) {
    $codec=New-Object System.Text.UTF8Encoding($false,$true)
    function Insert-Line([string]$name,[string]$anchor,[string]$value,[bool]$before=$false){
        $file=Join-Path $src $name
        $s=[IO.File]::ReadAllText($file,$codec)
        $i=$s.IndexOf($anchor,[StringComparison]::Ordinal)
        if($i -lt 0 -or $i -ne $s.LastIndexOf($anchor,[StringComparison]::Ordinal)){throw "Unexpected source layout in $name"}
        if($before){$i=$s.LastIndexOf([char]10,$i)+1}
        else{$i=$s.IndexOf([char]10,$i)+1}
        if(!$i){throw "Unexpected file ending in $name"}
        [IO.File]::WriteAllText($file,$s.Insert($i,$value+[char]10),$codec)
    }
    foreach($f in 'aim_walk.h','aim_walk_bridge.h','aim_magnum.h','aim_camera.h'){
        [IO.File]::Copy((Join-Path "$PSScriptRoot\aim" $f),(Join-Path $src $f),$false)
    }
    Insert-Line proxy.cpp '#include "mod_hooks.h"' '#include "aim_walk_bridge.h"'
    Insert-Line proxy.cpp 're3exe::gRunning=exe;' '    aimwalk::verified=fileHash;' $true
    Insert-Line proxy.cpp 'glock::install();' '  aimwalk::recoveryButton=[](int ofs){return re3menu::detail::ActiveBackupSlot()?re3menu::onBackupValue(ofs):-1;}; aimwalk::install(modelActive&&!modelParity);'
    Insert-Line model_integration.h 'struct ActorRuntime{' '    aimwalk::MagnumArm magnumArm;'
    Insert-Line model_integration.h '    if(headGone){' '    if(context.isPlayer&&!modelParity&&boneCount==15)aimwalk::render(bones,context.actor);' $true
    Insert-Line model_integration.h '    if(!body->skirt.points.empty()){' '    if(context.isPlayer&&!modelParity&&boneCount==15)aimwalk::applyMagnum(bones,actor.magnumArm,context.actor,context.serial);' $true
    Insert-Line widescreen.h '#include "exe_map.h"' '#include "aim_camera.h"'
    Insert-Line widescreen.h 'gRun.window.Update(w)' '    aimcam::follow(w,GetTickCount());' $true
}
