param(
    [string]$Compiler = 'D:\Dev-Cpp\MinGW64\bin\g++.exe',
    [string]$Name = 'HSIViewer-Win64.exe'
)
$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
$bin = Join-Path $root '便携版'
New-Item -ItemType Directory -Path $bin -Force | Out-Null
$toolBin = Split-Path -Parent $Compiler
$res = Join-Path $root 'src\app-res.o'
Push-Location (Join-Path $root 'src')
try {
    & (Join-Path $toolBin 'windres.exe') '-i' 'app.rc' '-o' $res
    if ($LASTEXITCODE -ne 0) { throw 'Resource compiler failed' }
    & $Compiler '-std=c++11' '-O2' '-s' '-static' '-static-libgcc' '-static-libstdc++' '-municode' '-mwindows' '-DUNICODE' '-D_UNICODE' '-D_WIN32_WINNT=0x0601' '-DWINVER=0x0601' '-finput-charset=UTF-8' '-fexec-charset=UTF-8' 'app.cpp' 'envi.cpp' $res '-o' (Join-Path $bin $Name) '-lcomctl32' '-lcomdlg32' '-lgdi32' '-lgdiplus' '-lole32' '-lshell32' '-luxtheme' '-Wl,--major-os-version,6,--minor-os-version,1,--major-subsystem-version,6,--minor-subsystem-version,1'
    if ($LASTEXITCODE -ne 0) { throw 'C++ build failed' }
} finally { Pop-Location }
Get-Item -LiteralPath (Join-Path $bin $Name) | Select-Object FullName,Length
