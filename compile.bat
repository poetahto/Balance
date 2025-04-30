@echo off

fxc /nologo /T ps_5_0 /E PSMain /Fo build\shader_ps.cso shader.hlsl
fxc /nologo /T vs_5_0 /E VSMain /Fo build\shader_vs.cso shader.hlsl

echo Compiling resources
rc /nologo /fo build\timesplit.res timesplit.rc

echo Compiling code

REM vvv RELEASE COMPILE vvv
cl timesplit_win32.cpp build\timesplit.res /nologo /WX /W3 /O2 /GS- /Fe:build\balance.exe /Fo:build\ /Fd:build\ /link /fixed /incremental:no /opt:icf /opt:ref /subsystem:windows libvcruntime.lib

REM vvv DEBUG COMPILE vvv
REM cl timesplit_win32.cpp build\timesplit.res /nologo /WX /W3 /Od /Zi /GS- /Fe:build\balance.exe /Fo:build\ /Fd:build\ /link /fixed /incremental:no /opt:icf /opt:ref /subsystem:windows libvcruntime.lib
