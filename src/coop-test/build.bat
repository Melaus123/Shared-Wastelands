@echo off
rem Build and RUN coop_test.exe - the offline suite (P7u, design-offline-tests 4b).
rem P7y: it also sweeps src\common\loadlatch.h (the world-generation latch, F610). That header is
rem header-only and pure, so it needs no extra translation unit here - only the /I ..\common below.
rem Keep this file pure ASCII (see note in tools\vc2010-env.bat). VS2010 cl wants /FeNAME with NO colon (F025).
rem NO /GL and NO /LTCG, like the plugin since owner decision 1807; this exe links nothing but the CRT.
setlocal
call "%~dp0..\..\tools\vc2010-env.bat" || exit /b 1
cd /d "%~dp0"

rem /bigobj: test_main.cpp held more sections than the default object format allows (error C1128); kept for each part.
rem Owner decision 1204: the suite is test_main.cpp (the runner, the table, the newer tests) plus suite_part1..7.cpp
rem (older tests) sharing suite.h, so /MP8 compiles them side by side. The run order is kTests in test_main.cpp.
rem SW_SUITE_FULL=1 in the environment (a release build): test_main.cpp is optimised too (see its head).
set "SWSUITEFULL="
if defined SW_SUITE_FULL set "SWSUITEFULL=/DSW_SUITE_FULL"
echo [STEP] offline suite compile %time%
cl /nologo /MP8 /O2 /EHsc /MD /W4 /bigobj /D_CRT_SECURE_NO_WARNINGS %SWSUITEFULL% ^
   /I ..\common ^
   test_main.cpp suite_part1.cpp suite_part2.cpp suite_part3.cpp suite_part4.cpp suite_part5.cpp suite_part6.cpp suite_part7.cpp suite_part8.cpp ^
   ..\common\clockmath.cpp ..\common\storemeta.cpp ..\common\addrtable.cpp ..\common\sigtable.cpp ..\common\writerladder.cpp ..\common\cfgtext.cpp ..\common\steamprobe.cpp ^
   ..\common\fileprobe.cpp ..\coop-plugin\u8file.cpp ^
   /Fecoop_test.exe ^
   /link /MACHINE:X64 /SUBSYSTEM:CONSOLE shell32.lib
if errorlevel 1 (
    echo BUILD FAILED ^(tests: compile^)
    exit /b 1
)

rem Run it by FULL PATH: this environment has NoDefaultCurrentDirectoryInExePath set, so a bare
rem `coop_test.exe` reports "is not recognized" (errorlevel 9009) and would fail the build for the
rem wrong reason - a build gate that cannot tell "a test failed" from "the runner was not found" is
rem worse than none.
rem `if errorlevel 1` is true only for codes of 1 and above: a crash ends the runner with a negative code
rem (0xC0000005 = -1073741819), so the gate tests for any code other than 0.
echo [STEP] offline suite run %time%
"%~dp0coop_test.exe"
if not "%errorlevel%"=="0" (
    echo BUILD FAILED ^(tests: a test FAILED or the runner crashed, exit %errorlevel% - the DLL was NOT relinked^)
    exit /b 1
)
endlocal
