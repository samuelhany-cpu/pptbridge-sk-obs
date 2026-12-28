@echo off
setlocal EnableExtensions DisableDelayedExpansion
rem PPTBridge Windows installer. No temporary scripts or PowerShell launcher.
set "NO_PAUSE=0"
if /I "%~2"=="--no-pause" set "NO_PAUSE=1"
set "EXIT_CODE=1"
set "OBS_ROOT="
set "ROOT=%~dp0"
set "SRC_DLL=%ROOT%obs-plugins\64bit\pptbridge-obs.dll"
set "SRC_DATA=%ROOT%data\obs-plugins\pptbridge-obs"

echo PPTBridge SK for OBS - Windows installer
echo.
if not exist "%SRC_DLL%" goto missing_package
if not exist "%SRC_DATA%\locale\en-US.ini" goto missing_package
if not exist "%SRC_DATA%\locale\en-GB.ini" goto missing_package

rem An explicit root always wins and never falls back to another OBS copy.
if not "%~1"=="" goto explicit_root
if exist "%ProgramW6432%\obs-studio\bin\64bit\obs64.exe" set "OBS_ROOT=%ProgramW6432%\obs-studio"
if not defined OBS_ROOT if exist "%ProgramFiles%\obs-studio\bin\64bit\obs64.exe" set "OBS_ROOT=%ProgramFiles%\obs-studio"
if not defined OBS_ROOT if exist "%ProgramFiles(x86)%\obs-studio\bin\64bit\obs64.exe" set "OBS_ROOT=%ProgramFiles(x86)%\obs-studio"
if not defined OBS_ROOT goto missing_obs
goto root_found

:explicit_root
set "OBS_ROOT=%~f1"
if not exist "%OBS_ROOT%\bin\64bit\obs64.exe" goto missing_obs

:root_found
echo OBS folder: "%OBS_ROOT%"
echo.
rem Do not forcibly close OBS or risk modifying a DLL during a live production.
tasklist /FI "IMAGENAME eq obs64.exe" /NH 2>nul | findstr /I /C:"obs64.exe" >nul
if not errorlevel 1 goto obs_running

set "TARGET_PLUGIN=%OBS_ROOT%\obs-plugins\64bit"
set "TARGET_DATA_PARENT=%OBS_ROOT%\data\obs-plugins"
set "TARGET_DLL=%TARGET_PLUGIN%\pptbridge-obs.dll"
set "TARGET_DATA=%TARGET_DATA_PARENT%\pptbridge-obs"
set "ID=%RANDOM%-%RANDOM%-%RANDOM%"
set "STAGED_DLL=%TARGET_PLUGIN%\pptbridge-obs.dll.install-%ID%"
set "STAGED_DATA=%TARGET_DATA_PARENT%\pptbridge-obs.install-%ID%"
set "BACKUP_DLL=%TARGET_PLUGIN%\pptbridge-obs.dll.backup-%ID%"
set "BACKUP_DATA=%TARGET_DATA_PARENT%\pptbridge-obs.backup-%ID%"
set "OLD_DLL_MOVED=0"
set "OLD_DATA_MOVED=0"
set "NEW_DLL_PLACED=0"
set "NEW_DATA_PLACED=0"
set "ROLLBACK_ERROR=0"

if exist "%STAGED_DLL%" goto collision
if exist "%STAGED_DATA%" goto collision
if exist "%BACKUP_DLL%" goto collision
if exist "%BACKUP_DATA%" goto collision
echo == Staging plugin files ==
if not exist "%TARGET_PLUGIN%\." mkdir "%TARGET_PLUGIN%" 2>nul
if not exist "%TARGET_DATA_PARENT%\." mkdir "%TARGET_DATA_PARENT%" 2>nul
if not exist "%TARGET_PLUGIN%\." goto stage_failed
if not exist "%TARGET_DATA_PARENT%\." goto stage_failed

copy /B /Y "%SRC_DLL%" "%STAGED_DLL%" >nul 2>&1
if errorlevel 1 goto stage_failed
mkdir "%STAGED_DATA%" >nul 2>&1
if errorlevel 1 goto stage_failed
xcopy "%SRC_DATA%\*" "%STAGED_DATA%" /E /I /H /Y /Q >nul 2>&1
if errorlevel 1 goto stage_failed

rem Check the staged files byte-for-byte before touching the previous version.
fc /B "%SRC_DLL%" "%STAGED_DLL%" >nul 2>&1
if errorlevel 1 goto stage_failed
fc /B "%SRC_DATA%\locale\en-US.ini" "%STAGED_DATA%\locale\en-US.ini" >nul 2>&1
if errorlevel 1 goto stage_failed
fc /B "%SRC_DATA%\locale\en-GB.ini" "%STAGED_DATA%\locale\en-GB.ini" >nul 2>&1
if errorlevel 1 goto stage_failed

echo == Activating plugin ==
if not exist "%TARGET_DLL%" goto backup_data
move /Y "%TARGET_DLL%" "%BACKUP_DLL%" >nul 2>&1
if errorlevel 1 goto rollback
set "OLD_DLL_MOVED=1"

:backup_data
if not exist "%TARGET_DATA%\." goto activate_dll
move /Y "%TARGET_DATA%" "%BACKUP_DATA%" >nul 2>&1
if errorlevel 1 goto rollback
set "OLD_DATA_MOVED=1"

:activate_dll
move /Y "%STAGED_DLL%" "%TARGET_DLL%" >nul 2>&1
if errorlevel 1 goto rollback
set "NEW_DLL_PLACED=1"
move /Y "%STAGED_DATA%" "%TARGET_DATA%" >nul 2>&1
if errorlevel 1 goto rollback
set "NEW_DATA_PLACED=1"

echo == Verifying installed files ==
fc /B "%SRC_DLL%" "%TARGET_DLL%" >nul 2>&1
if errorlevel 1 goto rollback
fc /B "%SRC_DATA%\locale\en-US.ini" "%TARGET_DATA%\locale\en-US.ini" >nul 2>&1
if errorlevel 1 goto rollback
fc /B "%SRC_DATA%\locale\en-GB.ini" "%TARGET_DATA%\locale\en-GB.ini" >nul 2>&1
if errorlevel 1 goto rollback

rem Only remove previous-version backups after successful verification.
if "%OLD_DLL_MOVED%"=="1" del /F /Q "%BACKUP_DLL%" >nul 2>&1
if "%OLD_DATA_MOVED%"=="1" rmdir /S /Q "%BACKUP_DATA%" >nul 2>&1
echo.
echo PPTBridge SK was installed successfully.
echo Start OBS and open your existing PPTBridge Slide source.
echo Your scenes and presentation files have not been changed.
set "EXIT_CODE=0"
goto finish

:rollback
echo Installation failed during activation. Restoring the previous plugin.
if "%NEW_DLL_PLACED%"=="1" if exist "%TARGET_DLL%" del /F /Q "%TARGET_DLL%" >nul 2>&1
if "%NEW_DATA_PLACED%"=="1" if exist "%TARGET_DATA%\." rmdir /S /Q "%TARGET_DATA%" >nul 2>&1
if "%NEW_DLL_PLACED%"=="1" if exist "%TARGET_DLL%" set "ROLLBACK_ERROR=1"
if "%NEW_DATA_PLACED%"=="1" if exist "%TARGET_DATA%\." set "ROLLBACK_ERROR=1"
if "%OLD_DLL_MOVED%"=="1" (
  if exist "%TARGET_DLL%" (
    set "ROLLBACK_ERROR=1"
  ) else (
    move /Y "%BACKUP_DLL%" "%TARGET_DLL%" >nul 2>&1
    if errorlevel 1 set "ROLLBACK_ERROR=1"
  )
)
if "%OLD_DATA_MOVED%"=="1" (
  if exist "%TARGET_DATA%" (
    set "ROLLBACK_ERROR=1"
  ) else (
    move /Y "%BACKUP_DATA%" "%TARGET_DATA%" >nul 2>&1
    if errorlevel 1 set "ROLLBACK_ERROR=1"
  )
)
call :cleanup_stage
if "%ROLLBACK_ERROR%"=="1" (
  echo WARNING: Automatic rollback could not fully restore the previous plugin.
  echo Keep any backup files at:
  echo "%BACKUP_DLL%"
  echo "%BACKUP_DATA%"
) else (
  echo The previous plugin state was restored.
)
echo Close OBS and check the destination folder permissions before retrying.
goto finish

:stage_failed
call :cleanup_stage
echo Could not stage or verify the plugin. Existing plugin files were not changed.
echo If OBS is installed in Program Files, right-click INSTALL.cmd and choose Run as administrator.
echo For a custom OBS directory, run INSTALL.cmd with its exact path.
goto finish

:cleanup_stage
if exist "%STAGED_DLL%" del /F /Q "%STAGED_DLL%" >nul 2>&1
if exist "%STAGED_DATA%\." rmdir /S /Q "%STAGED_DATA%" >nul 2>&1
exit /b 0

:collision
echo A staging or backup path already exists. No plugin files were changed.
echo Run INSTALL.cmd again to generate a new staging name.
goto finish

:missing_package
echo Missing DLL or locale files. Extract the inner installer ZIP completely first.
goto finish

:missing_obs
echo No valid OBS folder was found at the selected path.
echo Run INSTALL.cmd "C:\Path\To\obs-studio"
echo The folder must contain bin\64bit\obs64.exe.
goto finish

:obs_running
echo OBS is currently running. Close every OBS Studio window and try again.
goto finish

:finish
if not "%NO_PAUSE%"=="1" pause
exit /b %EXIT_CODE%
