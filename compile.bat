@echo off

if not exist build mkdir build

fxc /nologo /T ps_5_0 /E PSMain /Fo build\shader_ps.cso shader.hlsl
fxc /nologo /T vs_5_0 /E VSMain /Fo build\shader_vs.cso shader.hlsl
rc /nologo /fo build\timesplit.res timesplit.rc

set FLAGS=/nologo /WX /W3 /GS- /link /fixed /incremental:no /opt:icf /opt:ref /subsystem:windows libvcruntime.lib
set OUTPUT=/Fe:build\balance.exe /Fo:build\ /Fd:build\
set SOURCES=timesplit_win32.cpp timesplit_d3d11.cpp timesplit.cpp build\timesplit.res

REM Release build
REM cl %SOURCES% /DNDEBUG /O2 %OUTPUT% %FLAGS%

REM Debug build
cl %SOURCES% /Od /Zi %OUTPUT% %FLAGS%
