param(
    [string]$Version = '',
    [string]$Dll = 'build\win32\adapters\re5\Release\dinput8.dll',
    [switch]$Unlocked,  # the everything-unlocked package: its own progress file, the normal one untouched
    [switch]$Manual,    # no installer: the files as they go in the game folder, copied by hand (Nexus Mods)
    [switch]$Plugin,    # by hand, as another dinput8.dll loader's plugin: plugins\RogueMercenaries.dll
    [switch]$OnlineTest, # manual package for the two-player online Rogue test with diagnostics enabled
    [switch]$TestBuild,  # a closed beta for testers: "test_build": true and configs\tests.json (see below)
    [switch]$FanMaps     # with the fan-made maps of mods\Maps, held back otherwise (see below)
)

# Builds dist\RogueMercenaries-<version>-installer.zip (not released; the user's own installs): Install.bat / Uninstall.bat (the
# scripts in installer\), the files they install (files\: dinput8.dll and the RogueMercenaries
# folder with the player adapter.json, the content configs and icons), README.txt, third-party
# licenses and a SHA-256 manifest. Never includes game files, a mod profile, logs or a
# developer config. The version defaults to kModVersion in adapters\re5\src\version.h.
#
# -Manual builds RogueMercenaries-<version>[-unlocked].zip instead, the release: no script or batch
# file (a mod site's scan flagged the installer's package, 2026-11-18), the ZIP's root laid out as
# the game folder (dinput8.dll, RogueMercenaries\), the README with by-hand install and uninstall
# steps, the licenses and the manifest inside RogueMercenaries\. The mod reads nothing the
# installer writes (install.json is the uninstaller's).
#
# Its dinput8.dll is the plugin loader too (adapters/re5/src/plugin_host.cpp: plugins\*.dll and *.asi,
# and *.asi next to the game), so another mod's dinput8.dll goes into plugins\ beside it. Every package
# has a plugins folder with a note (plugins\README.txt). From 0.2.6 to 0.2.72 it was the one release; since
# 0.3.0 the plugin one is released beside it (the user, 2026-11-23: "we go back to dual releases, but we
# will stop calling the other one manual, just release and the plugin version and the unlocked ones around";
# a player keeping the QoL fix's dinput8.dll: "I would much rather all other mods be loaded as plugins").
#
# -OnlineTest builds RogueMercenaries-<version>-online-test.zip using configs\adapter.online-diag.json.
# It includes two-player lobby, combat and intermission instructions for testers.
#
# -Plugin builds RogueMercenaries-<version>[-unlocked]-plugin.zip: the -Manual
# layout with the DLL as plugins\RogueMercenaries.dll, for another loader's plugins folder (2026-11-18,
# a player: "Rick and Maluc's fix depends on that very file"). The mod finds the game folder from the
# executable and runs once whichever way it loads.

$ErrorActionPreference = 'Stop'
if ($OnlineTest -and ($Plugin -or $Unlocked)) { throw '-OnlineTest cannot be combined with -Plugin or -Unlocked' }
if ($OnlineTest) { $Manual = $true }
if ($Plugin) { $Manual = $true }
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$dllPath = Join-Path $repoRoot $Dll
if (-not (Test-Path -LiteralPath $dllPath)) { throw "build the adapter first: $dllPath missing" }
if (-not $Version) {
    $header = Get-Content -LiteralPath (Join-Path $repoRoot 'adapters\re5\src\version.h') -Raw
    if ($header -notmatch 'kModVersion\[\]\s*=\s*"([^"]+)"') { throw 'kModVersion not found in version.h' }
    $Version = $Matches[1]
}
# The DLL must be the build of this version (its start line carries the version).
$dllText = [System.Text.Encoding]::ASCII.GetString([System.IO.File]::ReadAllBytes($dllPath))
if (-not $dllText.Contains($Version)) { throw "$dllPath is not a $Version build; rebuild it (scripts\build_core.ps1)" }

$player = Get-Content -LiteralPath (Join-Path $repoRoot 'configs\adapter.json') -Raw | ConvertFrom-Json
if ($player.developer_mode) { throw 'configs\adapter.json has developer_mode on; testers get the player config' }

$name = "RogueMercenaries-$Version"
# A test build's files say so (the user, 2026-12-09: "make a package 0.3.7b-TesterBuild"): RogueMercenaries-0.3.7b-TesterBuild[-unlocked][-plugin].zip; the game's version stays 0.3.7b.
if ($TestBuild) { $name += '-TesterBuild' }
if ($OnlineTest) {
    $name += '-online-test'
} else {
    if ($Unlocked) { $name += '-unlocked' }
    if ($Plugin) { $name += '-plugin' } elseif (-not $Manual) { $name += '-installer' }
}
$stage = Join-Path $repoRoot "build\package\$name"
if (Test-Path -LiteralPath $stage) { Remove-Item -LiteralPath $stage -Recurse -Force }
if ($Manual) {
    $files = $stage                               # the ZIP's root is the game folder
    $modFiles = Join-Path $files 'RogueMercenaries'
    $docs = $modFiles                             # README, licenses and manifest beside the mod's files
} else {
    $files = Join-Path $stage 'files'
    $modFiles = Join-Path $files 'RogueMercenaries'
    $docs = $stage
    New-Item -ItemType Directory -Force -Path (Join-Path $stage 'installer') | Out-Null
}
New-Item -ItemType Directory -Force -Path (Join-Path $modFiles 'configs\icons') | Out-Null
New-Item -ItemType Directory -Force -Path (Join-Path $modFiles 'configs\hud_names') | Out-Null
New-Item -ItemType Directory -Force -Path (Join-Path $modFiles 'configs\portraits') | Out-Null
New-Item -ItemType Directory -Force -Path (Join-Path $modFiles 'configs\element_badges') | Out-Null
New-Item -ItemType Directory -Force -Path (Join-Path $modFiles 'configs\charms') | Out-Null
New-Item -ItemType Directory -Force -Path (Join-Path $modFiles 'configs\guns') | Out-Null
New-Item -ItemType Directory -Force -Path (Join-Path $modFiles 'configs\map_pictures') | Out-Null
New-Item -ItemType Directory -Force -Path (Join-Path $modFiles 'configs\fonts') | Out-Null
New-Item -ItemType Directory -Force -Path (Join-Path $docs 'licenses') | Out-Null

# What goes into the game folder.
$pluginNote = $null
if ($Plugin) {
    New-Item -ItemType Directory -Force -Path (Join-Path $files 'plugins') | Out-Null
    Copy-Item -LiteralPath $dllPath -Destination (Join-Path $files 'plugins\RogueMercenaries.dll')
} else {
    Copy-Item -LiteralPath $dllPath -Destination (Join-Path $files 'dinput8.dll')
    # The other mods' folder, with a note (the DLL loads every .dll and .asi in it), and the mod itself again for the other
    # loaders (2026-12-01, the user: "with enhanced movement people still complain, there has to be an easier way"): when
    # Enhanced Movement's dinput8.dll (a plugin loader), the QoL fix's or an ASI loader's takes the game folder's place, it
    # loads Rogue Mercenaries from here; ours leaves both out (plugin_host.cpp), and only one copy ever runs.
    New-Item -ItemType Directory -Force -Path (Join-Path $files 'plugins') | Out-Null
    Copy-Item -LiteralPath $dllPath -Destination (Join-Path $files 'plugins\RogueMercenaries.dll')
    Copy-Item -LiteralPath $dllPath -Destination (Join-Path $files 'plugins\RogueMercenaries.asi')
    $pluginNote = @(
        'OTHER RESIDENT EVIL 5 MODS GO HERE',
        '',
        'Rogue Mercenaries'' dinput8.dll loads every .dll and .asi file in this folder when the game',
        'starts, as the RE5 plugin loaders do (and .asi files next to re5dx9.exe too).',
        '',
        'RogueMercenaries.dll and RogueMercenaries.asi in here are Rogue Mercenaries again, for the',
        'other loaders: if another mod''s dinput8.dll takes the game folder''s place (Enhanced',
        'Movement''s, the QoL fix''s, an ASI loader''s), it loads Rogue Mercenaries from here. Keep',
        'them. With Rogue Mercenaries'' own dinput8.dll they are left out; only one copy ever runs.',
        '',
        '- Enhanced Movement: install it the way its own page says, before or after Rogue',
        '  Mercenaries, its dinput8.dll too. Whichever dinput8.dll is in the game folder loads both.',
        '- A mod that comes as a dinput8.dll and loads other mods (the QoL fix, a plugin loader, an',
        '  ASI loader): keep its dinput8.dll if you like (do not copy Rogue Mercenaries'' then).',
        '- A dinput8.dll that loads no other mods (an input fix): move it in here, under its own',
        '  name or another (for example InputFix.dll).',
        '- A mod that comes as a plugin (.dll) or an .asi file: put it in here.',
        '',
        'The log (%LOCALAPPDATA%\RogueMercenaries\logs\adapter.log) says how Rogue Mercenaries was',
        'loaded and lists every file loaded from here, or why one was not.',
        '') -join "`n"
}
if ($OnlineTest) {
    Copy-Item -LiteralPath (Join-Path $repoRoot 'configs\adapter.online-diag.json') -Destination (Join-Path $modFiles 'adapter.json')
} else {
    Copy-Item -LiteralPath (Join-Path $repoRoot 'configs\adapter.json') -Destination (Join-Path $modFiles 'adapter.json')
}
# -TestBuild (2026-12-09, the user's Online: What's Next workshop, T1 "beta": closed-beta packages turn on bosses, more enemy
# types and champion fights online, the TEST BUILD and TESTS rows, and T3 "auto": their logs go to the desk on their own). A
# lettered version is a closed beta unless the user says it goes public. Its TESTS list is configs\tests.json, written by
# `python tools/bugdesk/bugdesk.py tests-config --version <v>` before packaging; public packages ship neither.
if ($TestBuild) {
    if (-not (Test-Path -LiteralPath (Join-Path $repoRoot 'configs\tests.json'))) { throw 'a test build needs configs\tests.json: run bugdesk.py tests-config first' }
    $adapterFile = Join-Path $modFiles 'adapter.json'
    $adapterText = Get-Content -LiteralPath $adapterFile -Raw
    $marker = '"developer_mode": false,'
    if (-not $adapterText.Contains($marker)) { throw "adapter.json has no $marker line to flag the package after" }
    [System.IO.File]::WriteAllText($adapterFile, $adapterText.Replace($marker, $marker + "`r`n  " + '"test_build": true,'), [System.Text.Encoding]::ASCII)
}
if ($Unlocked) {
    $adapterFile = Join-Path $modFiles 'adapter.json'
    $adapterText = Get-Content -LiteralPath $adapterFile -Raw
    $marker = '"developer_mode": false,'
    if (-not $adapterText.Contains($marker)) { throw "adapter.json has no $marker line to flag the package after" }
    [System.IO.File]::WriteAllText($adapterFile, $adapterText.Replace($marker, $marker + "`r`n  " + '"everything_unlocked": true,'), [System.Text.Encoding]::ASCII)
}
Get-ChildItem -LiteralPath (Join-Path $repoRoot 'configs') -Filter '*.json' -File |
    Where-Object { $_.Name -notlike 'adapter*.json' -and ($TestBuild -or $_.Name -ne 'tests.json') } |
    ForEach-Object { Copy-Item -LiteralPath $_.FullName -Destination (Join-Path $modFiles 'configs') }
Get-ChildItem -LiteralPath (Join-Path $repoRoot 'configs\icons') -Filter '*.png' -File |
    ForEach-Object { Copy-Item -LiteralPath $_.FullName -Destination (Join-Path $modFiles 'configs\icons') }
# Original, transparent artwork only. The game supplies its own gun models and textures.
New-Item -ItemType Directory -Force -Path (Join-Path $modFiles 'configs\finishes') | Out-Null
Get-ChildItem -LiteralPath (Join-Path $repoRoot 'configs\finishes') -Filter '*.png' -File |
    ForEach-Object { Copy-Item -LiteralPath $_.FullName -Destination (Join-Path $modFiles 'configs\finishes') }
# The HUD's character names (hud_names.json and its tiles, scripts/hud_names.py).
Get-ChildItem -LiteralPath (Join-Path $repoRoot 'configs\hud_names') -File | Where-Object { $_.Extension -in '.png', '.json' } |
    ForEach-Object { Copy-Item -LiteralPath $_.FullName -Destination (Join-Path $modFiles 'configs\hud_names') }
# Mod skins' pictures their downloads do not have (Ada's: the user's renders), used when the mod's folder has none.
Get-ChildItem -LiteralPath (Join-Path $repoRoot 'configs\portraits') -Filter '*.png' -File |
    ForEach-Object { Copy-Item -LiteralPath $_.FullName -Destination (Join-Path $modFiles 'configs\portraits') }
# The element badges on an element gun's inventory picture (scripts/element_badges.py; gun_looks.cpp).
Get-ChildItem -LiteralPath (Join-Path $repoRoot 'configs\element_badges') -Filter '*.png' -File |
    ForEach-Object { Copy-Item -LiteralPath $_.FullName -Destination (Join-Path $modFiles 'configs\element_badges') }
# The charms' pictures, drawn over the treasures they stand for (scripts/charm_pictures.py; gun_looks.cpp).
Get-ChildItem -LiteralPath (Join-Path $repoRoot 'configs\charms') -Filter '*.png' -File |
    ForEach-Object { Copy-Item -LiteralPath $_.FullName -Destination (Join-Path $modFiles 'configs\charms') }
# The named guns' own pictures where their weapon mod brings none: renders of the mods' models in the manner of the game's
# item pictures (scripts/gun_pictures; shown only while that mod's files are found).
Get-ChildItem -LiteralPath (Join-Path $repoRoot 'configs\guns') -Filter '*.png' -File |
    ForEach-Object { Copy-Item -LiteralPath $_.FullName -Destination (Join-Path $modFiles 'configs\guns') }
# The mod's own pictures of the maps the game's pictures don't show (map_pictures.json "file").
Get-ChildItem -LiteralPath (Join-Path $repoRoot 'configs\map_pictures') -Filter '*.jpg' -File |
    ForEach-Object { Copy-Item -LiteralPath $_.FullName -Destination (Join-Path $modFiles 'configs\map_pictures') }
# The mod's own models (scripts\drone_model: the partner's drone online, drone_flight.h kArchiveFile).
New-Item -ItemType Directory -Force -Path (Join-Path $modFiles 'configs\models') | Out-Null
Get-ChildItem -LiteralPath (Join-Path $repoRoot 'configs\models') -Filter '*.arc' -File |
    ForEach-Object { Copy-Item -LiteralPath $_.FullName -Destination (Join-Path $modFiles 'configs\models') }
if (-not (Test-Path -LiteralPath (Join-Path $modFiles 'configs\models\rmDrone.arc'))) { throw 'configs\models\rmDrone.arc is missing (scripts\drone_model\build.py)' }
# The mod's own animation edits (rm/motion_edits.h; roadmap a-loader-for-your-animation-edits): only the bytes changed
# (configs\motions\<edit>\*.rmedit, and its edit.json), never a whole motion list, a game file.
$motionsRoot = Join-Path $repoRoot 'configs\motions'
if (Test-Path -LiteralPath $motionsRoot) {
    $whole = @(Get-ChildItem -LiteralPath $motionsRoot -Recurse -File | Where-Object { $_.Extension -notin '.rmedit', '.json' })
    if ($whole.Count -gt 0) { throw "configs\motions holds $($whole.Count) file(s) that are not .rmedit or edit.json (a whole .lmt is a game file): $($whole[0].FullName)" }
    Get-ChildItem -LiteralPath $motionsRoot -Recurse -File | ForEach-Object {
        $relative = $_.FullName.Substring($motionsRoot.Length).TrimStart('\')
        $target = Join-Path (Join-Path $modFiles 'configs\motions') $relative
        New-Item -ItemType Directory -Force -Path (Split-Path -Parent $target) | Out-Null
        Copy-Item -LiteralPath $_.FullName -Destination $target
    }
}
# Held back (the user, 2026-12-15, asked whether the next version carries map pack 1 only: "Yes it should and add pack 2"):
# the fan-made maps of mods\Maps are built and on the test builds, but no package has them until the user names the version
# that does; -FanMaps then puts them in (or take this block out). Held back: off in the package's economy.json (no fan map in
# a run, no FAN MAPS row, none in CREDITS), no Maps folder in mods, nothing of them in its notes and README.txt.
$stagedEconomy = Join-Path $modFiles 'configs\economy.json'
if (-not $FanMaps) {
    $utf8 = New-Object System.Text.UTF8Encoding($false)
    $economyText = [System.IO.File]::ReadAllText($stagedEconomy, $utf8)
    $fanMapsOn = [regex]'("fan_maps": \{\s+"_comment": "(?:[^"\\]|\\.)*",\s+"enabled": )true'
    if ($fanMapsOn.Matches($economyText).Count -ne 1) { throw 'configs\economy.json: the line that switches fan_maps on is not there once; update package_release.ps1' }
    [System.IO.File]::WriteAllText($stagedEconomy, $fanMapsOn.Replace($economyText, '${1}false'), $utf8)
    Write-Host 'fan-made maps: held back (-FanMaps puts them in)'
} else {
    # The menus' pictures of the ones the mod knows: our own renders of them, their makers named beside each (economy.json
    # fan_maps.known; any other map has its floor plan drawn in the game).
    New-Item -ItemType Directory -Force -Path (Join-Path $modFiles 'configs\fan_maps') | Out-Null
    Get-ChildItem -LiteralPath (Join-Path $repoRoot 'configs\fan_maps') -Filter '*.jpg' -File |
        ForEach-Object { Copy-Item -LiteralPath $_.FullName -Destination (Join-Path $modFiles 'configs\fan_maps') }
}
# The mods folder made ready (the user, 2026-12-01: "already created directories where they only have to drop the zips? and
# some info"): a folder for each supported download with a note in it, HOW TO ADD MODS.txt, Custom\ for one's own guns.
& python (Join-Path $repoRoot 'scripts\mod_folders.py') (Join-Path $modFiles 'mods') $stagedEconomy
if ($LASTEXITCODE -ne 0) { throw 'scripts\mod_folders.py failed' }
# The menus' fonts (Kijuju Heat, 2026-11-29: Anton and Barlow Condensed, SIL Open Font License, their licenses beside them).
Get-ChildItem -LiteralPath (Join-Path $repoRoot 'configs\fonts') -File | Where-Object { $_.Extension -in '.ttf', '.txt' } |
    ForEach-Object { Copy-Item -LiteralPath $_.FullName -Destination (Join-Path $modFiles 'configs\fonts') }
# Wesker's style calls (style_voice.cpp; the user, 2026-12-03: "give the five file, that's no issue"): the game's own lines,
# cut by scripts\wesker_calls into build\style_calls (kept out of the public repository). No package goes without them.
$calls = Join-Path $repoRoot 'build\style_calls'
New-Item -ItemType Directory -Force -Path (Join-Path $modFiles 'sounds\style') | Out-Null
foreach ($letter in 'D', 'C', 'B', 'A', 'S') {
    $clip = Join-Path $calls "$letter.wav"
    if (-not (Test-Path -LiteralPath $clip)) { throw "build\style_calls\$letter.wav is missing: make them with scripts\wesker_calls\make_calls.py" }
    Copy-Item -LiteralPath $clip -Destination (Join-Path $modFiles 'sounds\style')
}
# His Uroboros form's two lines (style_voice.cpp; the Uroboros Wesker Oomph workshop, 2026-12-10, "his voice"), cut the same
# way: sounds\uroboros\transform.wav and end.wav.
New-Item -ItemType Directory -Force -Path (Join-Path $modFiles 'sounds\uroboros') | Out-Null
foreach ($line in 'transform', 'end') {
    $clip = Join-Path $calls "uroboros_$line.wav"
    if (-not (Test-Path -LiteralPath $clip)) {
        throw "build\style_calls\uroboros_$line.wav is missing: make it with scripts\wesker_calls\make_calls.py (uroboros_$line)"
    }
    Copy-Item -LiteralPath $clip -Destination (Join-Path (Join-Path $modFiles 'sounds\uroboros') "$line.wav")
}
# The four cue sounds and the SOUND tab's two samples (voice_out.cpp CueClip; the Sound and keys workshop, 2026-12-22): RE5's
# own sounds since the Cue sounds workshop (desk cue-sound, 2026-12-23), cut by scripts\cues\make_cues.py from this PC's game
# banks straight into sounds\cues; it stops when a bank isn't the one they were picked from (the player may swap them).
& python (Join-Path $repoRoot 'scripts\cues\make_cues.py') (Join-Path $modFiles 'sounds\cues')
if ($LASTEXITCODE -ne 0) { throw 'scripts\cues\make_cues.py failed' }
# The Merchant's and the announcer's voices (configs\voices.json, voice_out.cpp; the Merchant and announcer workshop,
# 2026-12-20): every pack's lines, made offline by scripts\voices\make_voices.py into build\voices\<pack>\<moment>\<take>.ogg
# (synthesized voices, no actor's; the .ogg beside each .wav master, a tenth of its size) or from sound files added on Rogue
# Desk (core\voices; RE4's Merchant's come from this PC's Resident Evil 4, 2005, by scripts\voices\re4_merchant.py). No
# package goes without every pack the SHOP sells. What is turned off there ("off", "off_lines") is left out; the game skips it
# by the same voices.json.
$voices = Join-Path $repoRoot 'build\voices'
foreach ($pack in (Get-Content -LiteralPath (Join-Path $repoRoot 'configs\voices.json') -Raw | ConvertFrom-Json).packs) {
    if ($pack.off) {
        Write-Host "voices: $($pack.id) is turned off, left out"
        continue
    }
    $off = @($pack.off_lines)
    $made = Join-Path $voices $pack.id
    $maker = if ($pack.id -eq 're4_merchant') { 'scripts\voices\re4_merchant.py (from the game''s own files)' }
        elseif ($pack.voice -and $pack.voice.model -eq 'files') { "Rogue Desk's Voices view (its sound files, or Remove it there)" }
        else { "scripts\voices\make_voices.py --pack $($pack.id)" }
    if (-not (Test-Path -LiteralPath $made)) {
        throw "build\voices\$($pack.id) is missing: make it with $maker (E:\Tools\kokoro-venv)"
    }
    $count = 0
    Get-ChildItem -LiteralPath $made -Directory | Where-Object { $off -notcontains $_.Name } | ForEach-Object {
        $moment = $_.Name
        $into = Join-Path $modFiles "sounds\voices\$($pack.id)\$moment"
        New-Item -ItemType Directory -Force -Path $into | Out-Null
        Get-ChildItem -LiteralPath $_.FullName -Filter '*.ogg' -File | Where-Object { $off -notcontains "$moment/$($_.BaseName)" } | ForEach-Object {
            Copy-Item -LiteralPath $_.FullName -Destination $into
            $count++
        }
    }
    if ($count -eq 0) { throw "build\voices\$($pack.id) has no lines: make it with $maker, or turn it off on Rogue Desk's Voices view" }
    Write-Host "voices: $($pack.id), $count lines"
}
# The Rogue soundtracks (configs\music.json, rm/albums.h; the user, 2026-12-07): each album's songs and cover, made from the
# composer's masters by scripts\music_pack.py into build\music\<album>\ (the masters are not in the public repository). A
# closed beta (a lettered version, 0.3.7a) has every album; a public release only those whose composer said yes to public
# releases ("public": true); the mod sells only an album whose songs are there.
$closedBeta = $Version -match '[a-z]$'
foreach ($album in (Get-Content -LiteralPath (Join-Path $repoRoot 'configs\music.json') -Raw | ConvertFrom-Json).albums) {
    if (-not $closedBeta -and -not $album.public) {
        Write-Host "music: album $($album.id) left out (closed betas only until its composer says yes to public releases)"
        continue
    }
    $made = Join-Path $repoRoot "build\music\$($album.id)"
    $into = Join-Path $modFiles "music\$($album.id)"
    New-Item -ItemType Directory -Force -Path $into | Out-Null
    # Not $files: that is the ZIP's staging root, written to below (0.3.6d's first try put plugins\README.txt there).
    $albumFiles = @($album.tracks | ForEach-Object { if ($_.file) { $_.file } else { "$($_.id).sngw" } })
    if ($album.cover) { $albumFiles += $album.cover }
    foreach ($albumFile in $albumFiles) {
        $albumSrc = Join-Path $made $albumFile
        if (-not (Test-Path -LiteralPath $albumSrc)) { throw "build\music\$($album.id)\$albumFile is missing: make it with python scripts\music_pack.py" }
        Copy-Item -LiteralPath $albumSrc -Destination $into
    }
    Write-Host "music: album $($album.id), $($album.tracks.Count) songs"
}

# Text files: Windows line endings, the version filled in.
function Write-Text([string]$text, [string]$dst, [string]$version) {
    $text = $text.Replace("`r`n", "`n").Replace("`n", "`r`n").Replace('{VERSION}', $(if ($TestBuild) { "$version (TESTER BUILD)" } else { $version }))
    [System.IO.File]::WriteAllText($dst, $text, [System.Text.Encoding]::ASCII)
}
if ($pluginNote) { Write-Text $pluginNote (Join-Path $files 'plugins\README.txt') $Version }
$installerSrc = Join-Path $repoRoot 'installer'
if (-not $Manual) {
    # The installer: scripts with the version filled in, batch files with Windows line endings.
    foreach ($script in @('install.ps1', 'uninstall.ps1')) {
        $text = (Get-Content -LiteralPath (Join-Path $installerSrc $script) -Raw).Replace('{VERSION}', $Version)
        Set-Content -LiteralPath (Join-Path $stage "installer\$script") -Value $text -Encoding ascii -NoNewline
    }
    foreach ($pair in @(@('Install.bat', 'Install.bat'), @('Uninstall.bat', 'Uninstall.bat'), @('game-uninstall.bat', 'installer\game-uninstall.bat'))) {
        Write-Text (Get-Content -LiteralPath (Join-Path $installerSrc $pair[0]) -Raw) (Join-Path $stage $pair[1]) $Version
    }
}

# README.txt; by hand, its install and uninstall sections are the manual steps.
$readmeText = (Get-Content -LiteralPath (Join-Path $installerSrc 'README.txt') -Raw).Replace("`r`n", "`n")
function Set-Section([string]$text, [string]$from, [string]$to, [string]$with) {
    $start = $text.IndexOf($from)
    if ($start -lt 0 -or $text.IndexOf($from, $start + 1) -ge 0) { throw "installer\README.txt: '$($from.Trim())' is not there once; update package_release.ps1" }
    $end = $text.IndexOf($to, $start + $from.Length)
    if ($end -lt 0) { throw "installer\README.txt: '$($to.Trim())' does not follow '$($from.Trim())'" }
    return $text.Substring(0, $start) + $with + $text.Substring($end)
}
$saveSteps = @(
    '  1. Close Resident Evil 5.',
    '  2. Recommended: copy your game save somewhere safe first. It is the file',
    '     <Steam folder>\userdata\<your number>\21690\remote\savedata.bin.',
    '     The mod is designed never to write your game save during a run.',
    '  3. Open the game folder: in Steam, right-click Resident Evil 5 > Manage > Browse local',
    '     files. It is the folder with re5dx9.exe.')
$keptProgress = @(
    '  Your progress (Credits, unlocks) is kept in %LOCALAPPDATA%\RogueMercenaries, not in the',
    '  game folder, so it carries over to a new version.',
    '  Fluffy Mod Manager installs this ZIP as it is: put it in its Games\RE5\Mods folder.',
    '  modinfo.ini is only for Fluffy; copied by hand, it does nothing.')
if ($Plugin) {
    $install = @('', 'INSTALL (WITH ANOTHER dinput8.dll MOD)',
        '  Only one dinput8.dll can be in the game folder, and two cannot be merged into one. Many',
        '  RE5 mods (the QoL fix, input fixes) come as a dinput8.dll that also loads other mods from',
        '  a plugins folder. This package runs Rogue Mercenaries as one of those plugins, so that',
        '  mod keeps its dinput8.dll, and an update is the same files copied over again.') + $saveSteps + @(
        '  4. Look next to dinput8.dll in that folder:',
        '     - There is a plugins folder: copy everything in this ZIP into the game folder.',
        '       RogueMercenaries.dll goes into the plugins folder, and the RogueMercenaries folder',
        '       next to re5dx9.exe. Do not copy any dinput8.dll. When updating, replace the files.',
        '     - There are .asi files instead (an ASI loader): put RogueMercenaries.dll next to them',
        '       and rename it RogueMercenaries.asi. The RogueMercenaries folder still goes next to',
        '       re5dx9.exe.',
        '     - Neither: that dinput8.dll may not load other mods, and this package will not run.',
        '       Post which mod it is on the Rogue Mercenaries page.',
        '  5. If you copied Rogue Mercenaries'' own dinput8.dll over the other mod''s earlier, that',
        '     mod is off: install it again the way you did the first time.') + $keptProgress + @('') -join "`n"
    $uninstall = @('', 'UNINSTALL',
        '  Close the game, then delete plugins\RogueMercenaries.dll (or RogueMercenaries.asi) and the',
        '  RogueMercenaries folder from the game folder. Costume mods you put in',
        '  RogueMercenaries\mods go with it: move that folder out first to keep them. The other',
        '  mod''s dinput8.dll and plugins stay as they are.',
        '  Your progress and logs stay in %LOCALAPPDATA%\RogueMercenaries; delete that folder too',
        '  to remove everything.') -join "`n"
    $uninstall += "`n"
    $gone = 'If it is gone, allow it and copy RogueMercenaries.dll back into the plugins folder.'
} else {
    $install = @('', 'INSTALL (BY HAND)') + $saveSteps + @(
        '  4. Copy everything in this ZIP into the game folder: dinput8.dll goes next to',
        '     re5dx9.exe, the RogueMercenaries and plugins folders beside it. When updating,',
        '     replace the files.',
        '  5. Other mods with a dinput8.dll of their own: whichever dinput8.dll ends up in the',
        '     game folder, Rogue Mercenaries runs. This one loads the other mods from plugins;',
        '     Enhanced Movement''s, the QoL fix''s or an ASI loader''s loads Rogue Mercenaries from',
        '     plugins (RogueMercenaries.dll and .asi there; keep them). So install Enhanced',
        '     Movement the way its page says, before or after this one. Only a dinput8.dll that',
        '     loads no other mods (an input fix) has to move: into plugins, under another name,',
        '     for example InputFix.dll.') + $keptProgress + @('') -join "`n"
    $uninstall = @('', 'UNINSTALL',
        '  Close the game, then delete dinput8.dll and the RogueMercenaries folder from the game',
        '  folder, and RogueMercenaries.dll and RogueMercenaries.asi from plugins. Costume mods',
        '  you put in RogueMercenaries\mods go with them: move that folder out',
        '  first to keep them. If you moved another mod''s dinput8.dll into plugins, move it back',
        '  next to re5dx9.exe and name it dinput8.dll again. If an earlier version was',
        '  installed with Install.bat, that mod''s dinput8.dll may be in RogueMercenaries\backup.',
        '  Your progress and logs stay in %LOCALAPPDATA%\RogueMercenaries; delete that folder too',
        '  to remove everything.',
        '  Optional: Steam > Resident Evil 5 > Properties > Installed Files > Verify integrity.', '') -join "`n"
    $gone = 'If it is gone, allow it and copy dinput8.dll back.'
}
if ($Manual) {
    $readmeText = Set-Section $readmeText "`nINSTALL`n" "`nOPTIONAL: COSTUME MODS" $install
    $readmeText = Set-Section $readmeText "`nUNINSTALL`n" "`nLICENSES" $uninstall
    $line = 'If it is gone, allow it and run Install.bat again.'
    if (-not $readmeText.Contains($line)) { throw "installer\README.txt: '$line' is not there; update package_release.ps1" }
    $readmeText = $readmeText.Replace($line, $gone)
    if ($Plugin) {
        $check = 'check that dinput8.dll'
        if (-not $readmeText.Contains($check)) { throw "installer\README.txt: '$check' is not there; update package_release.ps1" }
        $readmeText = $readmeText.Replace($check, 'check that plugins\RogueMercenaries.dll')
    }
}
if (-not $FanMaps) {
    $fanMapsNote = [regex]'(?s)  Maps\\<name> is for a fan-made map.*?which wait for it\.\n'
    if ($fanMapsNote.Matches($readmeText).Count -ne 1) { throw 'installer\README.txt: the lines on Maps\<name> are not there once; update package_release.ps1' }
    $readmeText = $fanMapsNote.Replace($readmeText, '')
    if ($readmeText -match '(?i)fan maps|fan-made map') { throw 'installer\README.txt names the fan-made maps elsewhere too; they are held back (-FanMaps puts them in)' }
}
if ($Unlocked) {
    $back = if ($Manual) { "game and copy the normal package's files over these." } else { 'game and run Install.bat from the normal package.' }
    $notice = @(
        'THIS IS THE EVERYTHING-UNLOCKED PACKAGE, FOR TRYING THINGS OUT',
        '  Every character, skin, perk, weapon, run length and hard boss is open from the start.',
        '  (A skin that wears another author''s costume mod still needs that mod.)',
        '  It plays on its own progress file, %LOCALAPPDATA%\RogueMercenaries\profile.unlocked.json.',
        '  Your normal progress (profile.json) is not used or changed. To go back to it, close the',
        "  $back",
        '', '') -join "`n"
    $readmeText = $notice + $readmeText
}
if ($Manual) {
    # No step may send the player to a script the package does not have (the uninstall note
    # about an earlier Install.bat install is the one mention allowed).
    $left = @([regex]::Matches($readmeText, '(?m)^.*(Install\.bat|Uninstall\.bat|installer).*$') |
        Where-Object { $_.Value -notmatch 'installed with Install\.bat' })
    if ($left.Count -gt 0) { throw "the manual README still names the installer: $(($left | ForEach-Object { $_.Value.Trim() }) -join ' | ')" }
}
Write-Text $readmeText (Join-Path $docs 'README.txt') $Version

# modinfo.ini at the ZIP's root, for Fluffy Mod Manager (the user, 2026-12-10: "add a modinfo.ini"). Checked
# with Fluffy 3.084 on a stand-in game folder: it installs the by-hand ZIP as it is, reads key=value lines
# ("name: value", its readme's form, is ignored), never copies modinfo.ini (nor .txt/.png) from the root into the
# game, and lists every RE5 mode under Other > Misc. Two packages of one name look the same in its list, so the
# name carries the version and the kind, in short words: its list cuts a name at about 37 characters and its
# panel at about 75. ASCII only (it refuses a Unicode modinfo.ini).
if ($Manual) {
    $kind = @()
    if ($TestBuild) { $kind += 'Tester' }
    if ($OnlineTest) { $kind += 'Online Test' }
    if ($Plugin) { $kind += 'Plugin' }
    if ($Unlocked) { $kind += 'Unlocked' }
    $modName = (@("Rogue Mercenaries $Version") + $kind) -join ' '
    $about = 'A roguelite mode for The Mercenaries: runs of arenas on a branching map, a boss every fourth, rewards and a shop between arenas, and Credits that unlock characters, skins, perks and guns. Solo, split screen or online (early test).'
    if ($Plugin) { $about += ' This one runs as a plugin of another mod''s dinput8.dll.' }
    if ($Unlocked) { $about += ' Everything unlocked, on a progress file of its own.' }
    # homepage: the mod's Nexus page (the user, 2026-12-10: "OsoLibertoso is the name", mods/1274); Fluffy shows a home button.
    $modInfo = @("name=$modName", 'version={VERSION}', 'author=OsoLibertoso', "description=$about",
        'category=!Other > Misc', 'homepage=https://www.nexusmods.com/residentevil5goldedition/mods/1274', '') -join "`n"
    Write-Text $modInfo (Join-Path $files 'modinfo.ini') $Version
}

if ($OnlineTest) {
    $onlineTestText = @(
        "ROGUE MERCENARIES $Version - ONLINE CO-OP TEST",
        '',
        'BOTH PLAYERS MUST',
        '  - Use this exact online-test package and the same current Steam game build.',
        '  - Play on separate machines with separate Steam accounts that own Resident Evil 5.',
        '  - Back up any existing Rogue Mercenaries install and close the game before installing.',
        '',
        'PLAY TOGETHER',
        '  1. Install this ZIP by following INSTALL (BY HAND) in README.txt.',
        '  2. On both devices, open PLAY GAME > ROGUE MERCENARIES > ONLINE CO-OP.',
        '     The host uses HOST ARENA to choose a starting map (Public Assembly is the default), then',
        '     chooses HOST PUBLIC. The guest selects the host in BROWSE HOSTS or uses QUICK',
        '     JOIN to keep searching until a compatible public lobby opens.',
        '     For an invite-only session, select HOST ARENA, then PRIVATE PARTY > HOST',
        '     PRIVATE PARTY. On the guest, open PRIVATE PARTY > JOIN FRIEND''S INVITE',
        '     before accepting the host''s RE5 invitation in Steam. Rogue checks the',
        '     lobby and readies both players. Public searches use worldwide matchmaking.',
        '  3. Fight the Rogue Majini as BSAA Chris and Sheva. Watch the shared supplies and',
        '     keys on both HUDs. Once you earn a key, have the guest open a chest and check',
        '     that it disappears on both screens. Either player can choose a reward and shop',
        '     while the other stays on results.',
        '  4. Buy a consumable twice if supplies and space allow. Each purchase uses shared',
        '     supplies and goes to the buyer. In ORGANIZE INVENTORY, select an item and',
        '     its new slot. Use LEAVE SHOP to vote while your partner is still shopping.',
        '     Both vote for a different map from the starting arena to test travel. Check',
        '     the map on both devices and look for your item in the slot you chose.',
        '     Buy a reward reroll token to redraw your own choices after the next clear.',
        '     MOD SETTINGS > MENU TEXT changes the text size throughout the Rogue menus.',
        '',
        'LIMITS',
        '  The online routes include Public Assembly, The Mines, Missile Area, Ship Deck',
        '  and Prison. At the fourth arena''s boss route, return to Online Co-op from',
        '  the Rogue menu. Earned Credits bank separately on both profiles at the',
        '  interrupted-run rate. If one player falls, the survivor can clear the arena',
        '  and travel to bring their partner back with their inventory. The shop supports',
        '  consumables, healing and rerolls. Heal-on-kill perks apply to their owner.',
        '  Bosses, other enemy types, weapon upgrades and offensive perk effects',
        '  are still in development.',
        '',
        '  Both players can use the default loadout. An optional personal testing loadout',
        '  applies only on the installation where its owner enables it.',
        '',
        'IF SOMETHING STOPS',
        '  Record the last screen each player saw. After closing RE5, send each device''s',
        '  %LOCALAPPDATA%\RogueMercenaries\logs\adapter.log and label it host or guest.',
        '', '') -join "`n"
    Write-Text $onlineTestText (Join-Path $docs 'ONLINE-TEST.txt') $Version
}

$licenses = @{
    'MinHook-LICENSE.txt' = 'third_party\minhook\LICENSE.txt'
    'DearImGui-LICENSE.txt' = 'third_party\imgui\LICENSE.txt'
    'nlohmann-json-LICENSE.MIT' = 'third_party\nlohmann\LICENSE.MIT'
    'UnRAR-license.txt' = 'third_party\unrar\license.txt'
    'LZMA-SDK.txt' = 'third_party\lzma\DOC\lzma-sdk.txt'
}
foreach ($license in $licenses.Keys) {
    Copy-Item -LiteralPath (Join-Path $repoRoot $licenses[$license]) -Destination (Join-Path $docs "licenses\$license")
}

$manifest = Get-ChildItem -LiteralPath $stage -Recurse -File | Sort-Object FullName | ForEach-Object {
    $rel = $_.FullName.Substring($stage.Length + 1)
    '{0}  {1}' -f (Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash, $rel
}
Set-Content -LiteralPath (Join-Path $docs 'SHA256SUMS.txt') -Value $manifest -Encoding ascii

$dist = Join-Path $repoRoot 'dist'
New-Item -ItemType Directory -Force -Path $dist | Out-Null
$zip = Join-Path $dist "$name.zip"
if (Test-Path -LiteralPath $zip) { Remove-Item -LiteralPath $zip }
if ($Manual) {
    # The ZIP's root is what goes into the game folder; entry paths with "/" (the ZIP standard;
    # Compress-Archive in Windows PowerShell 5.1 writes "\").
    Add-Type -AssemblyName System.IO.Compression, System.IO.Compression.FileSystem
    $archive = [System.IO.Compression.ZipFile]::Open($zip, [System.IO.Compression.ZipArchiveMode]::Create)
    try {
        Get-ChildItem -LiteralPath $stage -Recurse -File | Sort-Object FullName | ForEach-Object {
            $entry = $_.FullName.Substring($stage.Length + 1).Replace('\', '/')
            [void][System.IO.Compression.ZipFileExtensions]::CreateEntryFromFile($archive, $_.FullName, $entry,
                [System.IO.Compression.CompressionLevel]::Optimal)
        }
    } finally {
        $archive.Dispose()
    }
} else {
    # The ZIP holds one folder, so extracting it never scatters files.
    Compress-Archive -Path $stage -DestinationPath $zip
}
"package: $zip ($([math]::Round((Get-Item -LiteralPath $zip).Length / 1MB, 1)) MB, $((Get-ChildItem -LiteralPath $stage -Recurse -File).Count) files)"
"sha256:  $((Get-FileHash -LiteralPath $zip -Algorithm SHA256).Hash)"
