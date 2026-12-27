@echo off
rem Build and RUN coop_test.exe - the offline suite (P7u, design-offline-tests 4b).
rem P7y: it also sweeps src\common\loadlatch.h (the world-generation latch, F610). That header is
rem header-only and pure, so it needs no extra translation unit here - only the /I ..\common below.
rem Keep this file pure ASCII (see note in tools\vc2010-env.bat). VS2010 cl wants /FeNAME with NO colon (F025).
rem NO /GL and NO /LTCG, like the plugin since owner decision 1807; this exe links nothing but the CRT.
rem "build.bat compile" makes coop_test.exe and does not run it: src\coop-plugin\build.bat runs it beside its own compile. With no
rem argument it is run here and a failure is this file's own exit code.
setlocal
if not "%~1"=="" if /i not "%~1"=="compile" (
    echo BUILD FAILED ^(tests: unknown argument "%~1" - the only one is compile^)
    exit /b 1
)
call "%~dp0..\..\tools\vc2010-env.bat" || exit /b 1
cd /d "%~dp0"
rem Some tests make their scratch files in the build folder at the top of the source; a fresh clone has none.
if not exist "%~dp0..\..\build" mkdir "%~dp0..\..\build"

rem /bigobj: test_main.cpp held more sections than the default object format allows (error C1128); kept for each part.
rem Owner decision 1204: the suite is test_main.cpp (the runner, the table, the newer tests) plus suite_part1..8.cpp
rem (older tests) sharing suite.h, so /MP8 compiles them side by side. The run order is kTests in test_main.cpp.
rem The three largest of them are compiled in parts, which tools\split_big_sources.py makes from them at each build and checks
rem (every test in exactly one part, the table in part 1): the sources stay the only files to read and change, and a message for
rem test_main_3.cpp(4711) is test_main.cpp's line 4711. The parts and all objects go to ..\coop-plugin\obj\suite\, with what the
rem plugin's build makes. order.rsp there is the list below, the longest compiles first.
rem SW_SUITE_FULL=1 in the environment (a release build): test_main.cpp is optimised too (see its head).
set "SWSUITEFULL="
if defined SW_SUITE_FULL set "SWSUITEFULL=/DSW_SUITE_FULL"
set SUITE_OBJ=..\coop-plugin\obj\suite
set SUITE_SRC=%SUITE_OBJ%\test_main_1.cpp %SUITE_OBJ%\test_main_2.cpp %SUITE_OBJ%\test_main_3.cpp %SUITE_OBJ%\test_main_4.cpp %SUITE_OBJ%\test_main_5.cpp %SUITE_OBJ%\test_main_6.cpp ^
   suite_part1.cpp suite_part2.cpp suite_part3.cpp suite_part4.cpp suite_part5.cpp suite_part6.cpp ^
   %SUITE_OBJ%\suite_part7_1.cpp %SUITE_OBJ%\suite_part7_2.cpp %SUITE_OBJ%\suite_part7_3.cpp %SUITE_OBJ%\suite_part8_1.cpp %SUITE_OBJ%\suite_part8_2.cpp %SUITE_OBJ%\suite_part8_3.cpp ^
   ..\common\clockmath.cpp ..\common\storemeta.cpp ..\common\addrtable.cpp ..\common\sigtable.cpp ..\common\writerladder.cpp ..\common\cfgtext.cpp ..\common\steamprobe.cpp ^
   ..\common\fileprobe.cpp ..\coop-plugin\u8file.cpp
echo [STEP] offline suite split %time%
python -I "%~dp0..\..\tools\split_big_sources.py" test_main suite_part7 suite_part8 --src . --out %SUITE_OBJ% --order %SUITE_OBJ%\order.rsp --compile %SUITE_SRC%
if errorlevel 1 (
    echo BUILD FAILED ^(tests: split sources - see FAULT or FAIL above^)
    exit /b 1
)
del /q %SUITE_OBJ%\*.obj 2>nul
echo [STEP] offline suite compile %time%
cl /nologo /MP8 /O2 /EHsc /MD /W4 /bigobj /D_CRT_SECURE_NO_WARNINGS %SWSUITEFULL% ^
   /I ..\common /Fo%SUITE_OBJ%\ ^
   /c @%SUITE_OBJ%\order.rsp
if errorlevel 1 (
    echo BUILD FAILED ^(tests: compile^)
    exit /b 1
)
rem The link takes the objects in SUITE_SRC's own order, test_main's parts FIRST: they are compiled without optimisation, and the
rem linker keeps the first copy of an inline function that several objects hold. An optimised copy called from test_main crashes:
rem it writes a returned struct with movdqa to a place that an unoptimised caller aligns to 8 only.
set "SUITE_OBJS="
for %%f in (%SUITE_SRC%) do call set "SUITE_OBJS=%%SUITE_OBJS%% %SUITE_OBJ%\%%~nf.obj"
link /nologo /OUT:coop_test.exe /MACHINE:X64 /SUBSYSTEM:CONSOLE %SUITE_OBJS% shell32.lib
if errorlevel 1 (
    echo BUILD FAILED ^(tests: link^)
    exit /b 1
)
python -I "%~dp0..\..\tools\split_big_sources.py" --objects %SUITE_OBJ%
if errorlevel 1 (
    echo BUILD FAILED ^(tests: split objects - see SPLIT OBJECTS above^)
    exit /b 1
)

if /i "%~1"=="compile" exit /b 0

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
