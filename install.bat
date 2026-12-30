@echo off
setlocal
set "DIR=%~dp0"
if "%DIR:~-1%"=="\" set "DIR=%DIR:~0,-1%"

echo === XHSERIAL auxiliary application ===
echo Folder: %DIR%
echo.

if not exist "%DIR%\xhserial.dll" (
  echo [ERROR] xhserial.dll not found. Run build.bat first.
  pause
  exit /b 1
)
if not exist "%DIR%\symbols\xh.sym" (
  echo [WARN] symbols\xh.sym missing - symbol insertion will fail.
)
if not exist "%DIR%\text" (
  echo [ERROR] text folder missing - Creo cannot initialize xhserial.
  pause
  exit /b 1
)

set "MSG_OLD="
if exist "%DIR%\text\usascii\xhserial.txt" (
  findstr /c:"XhSerialPanelBtn" "%DIR%\text\usascii\xhserial.txt" >nul
  if errorlevel 1 set "MSG_OLD=1"
)
if exist "%DIR%\text\chinese_cn\xhserial.txt" (
  findstr /c:"XhSerialPanelBtn" "%DIR%\text\chinese_cn\xhserial.txt" >nul
  if errorlevel 1 set "MSG_OLD=1"
)
if defined MSG_OLD (
  echo [WARN] text\xhserial.txt is outdated - missing new command keys.
  echo        xhserial.dll will auto-repair it on Start; no manual copy needed.
  echo.
)

echo %DIR% | findstr /c:" " >nul
if not errorlevel 1 (
  echo [WARN] Folder path contains spaces.
  echo        Creo TOOLKIT registration files may fail to parse such paths.
  echo        Recommended: move this whole folder to e.g. D:\XhSerialToolkit
  echo        and run install.bat there again.
  echo.
)

(
echo name xhserial
echo startup dll
echo exec_file %DIR%\xhserial.dll
echo text_dir %DIR%\text
echo allow_stop TRUE
echo end
) > "%DIR%\xhserial.dat"

if not exist "%DIR%\text\toolkitribbonui.rbn" (
  echo [INFO] text\toolkitribbonui.rbn missing.
  echo        Use Customize Ribbon in Creo to create the "Serial Tools" tab
  echo        once; until then, the 2 commands appear in TOOLKIT - Tools.
  echo.
)

echo [OK] Created: %DIR%\xhserial.dat
echo.
echo In Creo:
echo   1. Tools - Auxiliary Applications
echo   2. Register, select xhserial.dat
echo   3. Select xhserial, click Start
echo   4. No panel pops up on startup. Click "Serial Options..." to show the
echo      modeless panel with inline inputs: Next Number, Angle, Height, Scale,
echo      Current Symbol, plus Select Symbol / Auto Symbol / Insert Serial /
echo      Close (Height and Scale are linked; the panel stays above the
echo      active Creo window while inserting)
echo   5. Only two commands are registered: Serial Options... (to show the
echo      panel) and Add Subdirs to Search Path (session-only, config.pro is
echo      never modified). To show them in a custom ribbon tab, see README.txt
echo      "Creating the Serial Tools ribbon tab" (one-time setup creating
echo      text\toolkitribbonui.rbn). Otherwise find them in TOOLKIT - Tools.
echo   6. Click Insert Serial in the panel; left click to place, middle/right
echo      to finish
echo   7. To disable: select xhserial and click Stop
echo.
echo xhserial.ini: line1=next number, line2=AUTO or .sym path,
echo                line3=variable text name (default A),
echo                line4=angle in degrees, line5=height (0=default),
echo                line6=scale relative to default (1=default).
echo.
pause
