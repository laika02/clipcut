@echo off
rem One-step Windows release build: fetch the pinned toolchain, build, test,
rem package, then check the extracted package the way the release gate does.
rem Needs only Python 3.14 (python.org). Double-click or run from a terminal.
setlocal
cd /d "%~dp0"
where python >nul 2>nul || (echo Install Python 3.14 from https://www.python.org/downloads/ and tick "Add python.exe to PATH". & pause & exit /b 1)
python packaging\build-windows.py || goto failed
python packaging\package-windows.py || goto failed
set "CLIPCUT_OBJDUMP=%CD%\.deps\windows\mingw64\bin\objdump.exe"
for %%f in (dist\ClipCut-*-windows-x64.zip) do set "PACKAGE=%%f"
python packaging\validate-package.py "%PACKAGE%" --out gate-windows || goto failed
echo.
echo Release package ready: %CD%\%PACKAGE%
pause
exit /b 0
:failed
echo.
echo Build failed. The messages above say where; gate details are in gate-windows\gate-report.json.
pause
exit /b 1
