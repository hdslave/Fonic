@echo off
rem Builds and runs the DrumVoice A/B + timing harness with MSVC (x64, /O2).
setlocal
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
cd /d "%~dp0"
if not exist out mkdir out
cl /nologo /std:c++17 /O2 /EHsc /W3 /Fo:out\ /Fe:out\dsp_bench.exe dsp_bench.cpp || exit /b 1
out\dsp_bench.exe %*
