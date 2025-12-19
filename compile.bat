@echo off

if not exist build mkdir build

fxc /nologo /T ps_5_0 /E PSMain /Fo build\shader_ps.cso shader.hlsl
fxc /nologo /T vs_5_0 /E VSMain /Fo build\shader_vs.cso shader.hlsl
rc /nologo /fo build\timesplit.res timesplit.rc

REM Release build
cl /nologo timesplit_win32.cpp build\timesplit.res /DNDEBUG /WX /W3 /O2 /GS- /Fe:build\balance.exe /Fo:build\ /Fd:build\ /link /fixed /incremental:no /opt:icf /opt:ref /subsystem:windows libvcruntime.lib

REM Debug build
REM cl /nologo timesplit_win32.cpp build\timesplit.res /WX /W3 /Od /Zi /GS- /Fe:build\balance.exe /Fo:build\ /Fd:build\ /link /fixed /incremental:no /opt:icf /opt:ref /subsystem:windows libvcruntime.lib
