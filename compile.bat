@echo off

fxc /nologo /T ps_5_0 /E PSMain /Fo build\shader_ps.cso shader.hlsl
fxc /nologo /T vs_5_0 /E VSMain /Fo build\shader_vs.cso shader.hlsl

echo Compiling resources
rc /nologo /fo build\timesplit.res timesplit.rc

echo Compiling code
cl /nologo /MD timesplit_win32.cpp build\timesplit.res /Fe:build\balance.exe /Fo:build\ /Fd:build\
