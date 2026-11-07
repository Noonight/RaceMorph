@echo off
setlocal
cd /d "%~dp0"
set "BIN=C:\Users\Gangr\AppData\Local\Programs\Swift\Toolchains\6.2.3+Asserts\usr\bin"
"%BIN%\llvm-dlltool.exe" -m i386 -k -d kernel32.def -l kernel32.lib
if errorlevel 1 exit /b 1
"%BIN%\llvm-dlltool.exe" -m i386 -k -d user32.def -l user32.lib
if errorlevel 1 exit /b 1
"%BIN%\clang.exe" -target i686-pc-windows-msvc -c -O2 -fno-builtin -fno-stack-protector -fno-strict-aliasing test_player.c -o test_player.obj
if errorlevel 1 exit /b 1
"%BIN%\lld-link.exe" /MACHINE:X86 /SUBSYSTEM:CONSOLE /LARGEADDRESSAWARE /NODEFAULTLIB /DYNAMICBASE:NO /BASE:0x400000 /ENTRY:mainCRTStartup /OUT:test_player.exe test_player.obj kernel32.lib user32.lib
if errorlevel 1 exit /b 1
test_player.exe
if errorlevel 1 exit /b %errorlevel%
echo All offline tests passed.
endlocal
