AIMWALK 1.4    /    STEAM + GOG    /    SOURCE KIT BETA
Resident Evil 3 (1999) for Windows, English, 3DD 1.60 Full or Lite

This is an unofficial source add-on for players who can compile locally.
It includes only AimWalk code, build and install tools, and checksums.
You need your own game and the stock 3DD 1.60 mod. No Dino Crisis files,
game assets, prebuilt renderer, saves or other gameplay mods are included.

PLAY
Hold Aim and R2 / RT together. Press D-pad Up to advance or Down to back up.
Release R2 / RT and keep aiming to aim high or low in place. Jill and Carlos
can move while aiming. Jill uses one hand when aiming the Magnum. The
walk modifier requires a controller with the right trigger on button 7.
If needed, check the controller in the 3DD F5 menu. The recovery controller
is supported when active. Use remastered mode with HD character models.

BEFORE YOU START
Use this kit only where you have permission to modify the base mod. Review
Suneater101's terms on the 3DD page. Keep any local builds private.
https://www.nexusmods.com/residentevil3nemesis/mods/136

Install the author's complete 3DD 1.60 first. If upgrading an old mod,
restore its stock renderer before applying the official update. Do not
overwrite custom renderers. This kit is separate from 3DD 1.50, REbirth,
Necropolis, the remake and the personal combined gameplay builds.

Use Windows 10/11, PowerShell 7, and Visual Studio or Build Tools with
Desktop development with C++, MSVC x86/x64 and a Windows SDK.
https://learn.microsoft.com/powershell/scripting/install/install-powershell-on-windows
https://visualstudio.microsoft.com/downloads/

SETUP
1. Close the game and launcher. Extract the whole ZIP to a writable folder
   outside the game. Read the scripts before running them.
2. Run Start.cmd and choose 1. Select ResidentEvil3.exe in your English
   install. Steam players can use Manage > Browse local files, then open
   4249120_Biohazard3\english. Do not choose the launcher.
3. Run Start.cmd again and choose 2. This downloads a fixed 3DD source
   revision from GitHub, checks 79 files and the build script, integrates
   AimWalk in a temporary copy, then compiles it on your PC. A successful
   build is saved in LocalBuild. The game is unchanged at this step.
4. Run Start.cmd and choose 3. Select the same EXE. The installer verifies
   your files and saves d3d9.dll.before-AimWalk-1.4 before switching the
   renderer. Keep this backup and the AimWalk-1.4.sha256 receipt together.
5. Launch normally. Select English on Steam. Try Jill's handgun in an open
   area. Check forward and backward movement, aim high/low after releasing
   the trigger, and camera transitions. Look for AIM_WALK ready 1.4 in
   runtime.log, then AIM_WALK motion and AIM_WALK pose after moving.

RESTORE
Close the game and launcher. Select 4 in Start.cmd and choose the same EXE.
This verifies the saved copy and restores the stock renderer. Restore before
updating or uninstalling 3DD. If verification fails, preserve your backup.
This kit never writes to your saves, game executables or pilot.ini.

BUILD DETAILS AND LIMITS
The automatic build needs internet access. For offline builds, obtain the
exact source revision below from the author. Run this in PowerShell 7 from
the extracted kit and replace the example folder with the source root.
.\AimWalk.ps1 -Action Build -SourcePath "C:\Projects\re3dd"
https://github.com/Suneater101/re3dd/tree/5b9a020887d7c743b1bec803adb1c30417211948

If local policy blocks a script, do not disable security settings. Ask the
device administrator for an approved build environment. If Check rejects
the game, confirm that the English game files and stock 1.60 are present.

Compiled against the pinned 1.60 source. Offline tests covered synthetic
Steam and GOG dispatch, trigger recovery, aim, camera and joint motion.
Install and restore were tested with a locally compiled renderer fixture.
Live Steam gameplay and the official 1.60 package have not been playtested.

Credit to Suneater101 for 3DD and to Capcom for the original game.
Free unofficial add-on. No affiliation with Capcom, Valve, GOG or 3DD.
