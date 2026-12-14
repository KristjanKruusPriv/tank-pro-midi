param([switch]$Test)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (!$vs) { throw 'Install Visual Studio Build Tools with Desktop development with C++.' }
$path = Join-Path $root 'build\clap-sdk'
$revision = 'e0657772aac32bb40ab383d9bc2e342ee77aab6a'
if (!(Test-Path $path)) {
    git clone https://github.com/free-audio/clap.git $path
    if ($LASTEXITCODE) { throw 'Could not download CLAP headers.' }
    git -C $path checkout --detach $revision
}
if ((git -C $path rev-parse HEAD) -ne $revision) { throw "Expected CLAP SDK $revision in $path" }
New-Item -ItemType Directory -Force -Path "$root\dist" | Out-Null
Push-Location $root
try {
    $python = if (Test-Path '.venv\Scripts\python.exe') { '.venv\Scripts\python.exe' } else { 'python' }
    & $python plugin/generate_catalog.py
    if ($LASTEXITCODE) { throw 'Effect catalog generation failed.' }
    if (!(Test-Path 'build\json-sdk')) {
        git clone --quiet --depth=1 --branch v3.12.0 https://github.com/nlohmann/json.git build/json-sdk
    }
    if ((git -C build/json-sdk rev-parse HEAD) -ne '55f93686c01528224f448c19128836e7df245f72') { throw 'Unexpected JSON library revision.' }
    $assets = 'wah','fx1','fx2','drive','nam','cab','eq','mod','delay','reverb'
    0..9 | ForEach-Object { '{0} RCDATA "desktop/assets/{1}.png"' -f (101+$_),$assets[$_] } | Set-Content build/pedals.rc -Encoding ascii
    @'
200 DIALOGEX 0,0,240,64
STYLE 0x80C800C0
FONT 9,"Segoe UI"
BEGIN
 EDITTEXT 201,8,8,224,16,0x80
 DEFPUSHBUTTON "OK",1,124,36,50,18
 PUSHBUTTON "Cancel",2,182,36,50,18
END
'@ | Add-Content build/pedals.rc -Encoding ascii
    $compiler = 'call "' + $vs + '\VC\Auxiliary\Build\vcvars64.bat" >nul && rc /nologo /fo build/pedals.res build/pedals.rc && cl /nologo /std:c++17 /EHsc /utf-8 /W4 /O2 /MT /DUNICODE /D_UNICODE /Ibuild\clap-sdk\include '
    $libraries = ' user32.lib gdi32.lib gdiplus.lib winmm.lib comdlg32.lib shlwapi.lib'
    $command = $compiler + '/LD plugin\tank_midi.cpp /Fobuild\tank_midi.obj build/pedals.res /link /OUT:dist\TankProMIDI.clap /IMPLIB:build\tank_midi.lib' + $libraries
    & cmd.exe /d /c $command
    if ($LASTEXITCODE) { throw 'CLAP build failed.' }
    if ($Test) {
        $testCommand = $compiler + 'plugin\test.cpp /Fobuild\test_suite.obj /Febuild\test_suite.exe /link' + $libraries
        & cmd.exe /d /c $testCommand
        if ($LASTEXITCODE) { throw 'Test build failed.' }
        & .\build\test_suite.exe
        if ($LASTEXITCODE) { throw 'Plug-in tests failed.' }
        Write-Output 'Tank Pro MIDI tests passed.'
    }
} finally { Pop-Location }
