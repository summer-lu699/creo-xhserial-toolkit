@echo off
setlocal
rem ============================================================
rem  Build xhserial.dll (Creo Pro/TOOLKIT x64), then unlock with PTC
rem  Auto-detects Creo 11 Toolkit SDK and VS 2022 C++ Build Tools.
rem ============================================================
set "DIR=%~dp0"
if "%DIR:~-1%"=="\" set "DIR=%DIR:~0,-1%"

rem --- 1. Auto-detect Creo root (contains ProToolkit.h) ---
if not defined CREO_DIR (
  for %%P in ("C:\Program Files\PTC" "D:\Program Files\PTC" "C:\PTC" "D:\PTC" "E:\Program Files\PTC") do (
    if exist "%%~P" (
      for /f "delims=" %%D in ('dir /ad /b "%%~P" 2^>nul ^| findstr /i /b "Creo"') do (
        if exist "%%~P\%%D\Common Files\protoolkit\includes\ProToolkit.h" set "CREO_DIR=%%~P\%%D"
      )
    )
  )
)
if not defined CREO_DIR (
  echo [ERROR] Creo with Pro/TOOLKIT SDK not found. Set CREO_DIR manually:
  echo   set "CREO_DIR=D:\Program Files\PTC\Creo 11.0.0.0"
  pause
  exit /b 1
)

rem --- 2. Auto-detect VS 2022 C++ x64 Build Tools ---
if not defined VS_PATH (
  for %%V in (
    "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools"
    "C:\Program Files\Microsoft Visual Studio\2022\BuildTools"
    "D:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools"
    "D:\Program Files\Microsoft Visual Studio\2022\BuildTools"
    "C:\Program Files\Microsoft Visual Studio\2022\Community"
    "C:\Program Files\Microsoft Visual Studio\2022\Professional"
    "D:\Program Files\Microsoft Visual Studio\2022\Community"
    "D:\Program Files\Microsoft Visual Studio\2022\Professional"
  ) do (
    if exist "%%~V\VC\Auxiliary\Build\vcvars64.bat" set "VS_PATH=%%~V"
  )
)
if not defined VS_PATH (
  echo [ERROR] Visual Studio C++ x64 Build Tools not found. Set VS_PATH manually.
  pause
  exit /b 1
)

set "TK_INC=%CREO_DIR%\Common Files\protoolkit\includes"
set "TK_LIB=%CREO_DIR%\Common Files\protoolkit\x86e_win64\obj"
set "UNLOCK_BAT=%CREO_DIR%\Parametric\bin\protk_unlock.bat"

echo Creo root : %CREO_DIR%
echo VS root   : %VS_PATH%
echo TK inc    : %TK_INC%
echo TK lib    : %TK_LIB%
echo.

if not exist "%TK_INC%\ProToolkit.h" (
  echo [ERROR] ProToolkit.h missing.
  pause
  exit /b 1
)
if not exist "%TK_LIB%\protk_dll_NU.lib" (
  echo [ERROR] protk_dll_NU.lib missing.
  pause
  exit /b 1
)
if not defined VCINSTALLDIR (
  call "%VS_PATH%\VC\Auxiliary\Build\vcvars64.bat"
  if errorlevel 1 (
    echo [ERROR] Failed to initialize MSVC x64 environment.
    pause
    exit /b 1
  )
)

pushd "%DIR%"
echo [1/3] Compiling xhserial.dll ...
cl /LD /nologo /W3 /D_WIN64 /D_CRT_SECURE_NO_WARNINGS /I"%TK_INC%" xhserial.c /link /LIBPATH:"%TK_LIB%" protk_dll_NU.lib ucore.lib udata.lib user32.lib advapi32.lib gdi32.lib winspool.lib ws2_32.lib mpr.lib netapi32.lib shell32.lib /OUT:xhserial.dll
if errorlevel 1 (
  echo [ERROR] Build failed.
  popd
  pause
  exit /b 1
)

echo.
echo [2/3] Unlocking with PTC protk_unlock (in ASCII temp path) ...
set "WORK=%TEMP%\xh_unlock_work"
if not exist "%WORK%" mkdir "%WORK%" >nul
copy /Y "%DIR%\xhserial.dll" "%WORK%\xhserial.dll" >nul
call "%UNLOCK_BAT%" "%WORK%\xhserial.dll"
if errorlevel 1 (
  echo [ERROR] Unlock failed. Check:
  echo   1. Creo TOOLKIT development license (option 14) is available
  echo   2. %WORK% contains no Chinese characters
  echo   DLL was built but is NOT unlocked - do not distribute it yet.
  popd
  pause
  exit /b 1
)
copy /Y "%WORK%\xhserial.dll" "%DIR%\xhserial.dll" >nul

echo.
echo [3/3] Done. Unlocked DLL: %DIR%\xhserial.dll
echo   Next: run install.bat, then in Creo register xhserial.dat
echo         under Tools - Auxiliary Applications and start it.
echo   NOTE: after any recompile, unlock again; never edit the DLL
echo         after unlocking (even one byte re-locks it).
echo.
popd
pause
