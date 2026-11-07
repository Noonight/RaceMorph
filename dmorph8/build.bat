@echo off
setlocal
cd /d "%~dp0"
rem Build x86 proxy using the installed Swift LLVM toolchain.
set "BIN=C:\Users\Gangr\AppData\Local\Programs\Swift\Toolchains\6.2.3+Asserts\usr\bin"
set "OUT=dinput8.dll"
echo [1/4] Import libraries...
"%BIN%\llvm-dlltool.exe" -m i386 -k -d kernel32.def -l kernel32.lib
if errorlevel 1 exit /b 1
"%BIN%\llvm-dlltool.exe" -m i386 -k -d user32.def -l user32.lib
if errorlevel 1 exit /b 1
echo [2/4] Compile...
"%BIN%\clang.exe" -target i686-pc-windows-msvc -c -O2 -fno-builtin -fno-stack-protector -fno-strict-aliasing dinput8.c -o dinput8.obj
if errorlevel 1 exit /b 1
echo [3/4] Link...
"%BIN%\lld-link.exe" /DLL /MACHINE:X86 /NODEFAULTLIB /ENTRY:DllMain@12 /DEF:dinput8.def /OUT:%OUT% dinput8.obj kernel32.lib user32.lib
if errorlevel 1 exit /b 1
echo [4/4] Deploy...
copy /Y "%OUT%" "..\%OUT%" >nul
if errorlevel 1 exit /b 1
echo Done. Restart WoW and use the RaceMorph addon (/rm).
endlocal