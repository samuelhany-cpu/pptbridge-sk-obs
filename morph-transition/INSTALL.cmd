@echo off
setlocal EnableExtensions DisableDelayedExpansion
set "ROOT=%~1"
if not defined ROOT set "ROOT=%ProgramFiles%\obs-studio"
set "SRC=%~dp0obs-plugins\64bit\morph-scene.dll"
set "DST=%ROOT%\obs-plugins\64bit\morph-scene.dll"
set "NEW=%DST%.new"
set "BAK=%DST%.previous"
if not exist "%ROOT%\bin\64bit\obs64.exe" (
  echo OBS 64-bit was not found at "%ROOT%".
  goto :fail
)
if not exist "%SRC%" (
  echo The installer package is incomplete. Extract all files first.
  goto :fail
)
if not exist "%ROOT%\obs-plugins\64bit\" (
  echo OBS plugin directory was not found.
  goto :fail
)
tasklist /fi "IMAGENAME eq obs64.exe" /nh 2>nul | findstr /i /c:"obs64.exe" >nul
if not errorlevel 1 (
  echo Close OBS Studio completely before installing Morph Scene.
  goto :fail
)
copy /b /y "%SRC%" "%NEW%" >nul
if errorlevel 1 goto :fail
fc /b "%SRC%" "%NEW%" >nul
if errorlevel 1 goto :fail
set "HADOLD=0"
if exist "%DST%" (
  copy /b /y "%DST%" "%BAK%" >nul
  if errorlevel 1 goto :fail
  set "HADOLD=1"
)
move /y "%NEW%" "%DST%" >nul
if errorlevel 1 goto :rollback
fc /b "%SRC%" "%DST%" >nul
if errorlevel 1 goto :rollback
echo Morph Scene installed. Start OBS and add "Morph Scene" in Scene Transitions.
echo Your existing plugins and scene collection have not been modified.
if /i not "%~2"=="--no-pause" pause
exit /b 0
:rollback
echo Installation verification failed. Restoring previous DLL...
if "%HADOLD%"=="1" (
  copy /b /y "%BAK%" "%DST%" >nul
) else (
  if exist "%DST%" del /q "%DST%"
)
:fail
if exist "%NEW%" del /q "%NEW%" >nul 2>&1
echo Installation failed. For Program Files, right-click INSTALL.cmd and select Run as administrator.
if /i not "%~2"=="--no-pause" pause
exit /b 1
