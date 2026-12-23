@echo off
setlocal EnableExtensions DisableDelayedExpansion
title Remove Ghost Type
set "INSTALL_DIR=%LOCALAPPDATA%\ghost_type"

echo.
echo  This removes Ghost Type, its settings and its portable compiler.
echo  Your notebooks stay where they are.
echo.
choice /c YN /m " Remove Ghost Type"
if errorlevel 2 exit /b 0
cd /d "%TEMP%"

if not exist "%INSTALL_DIR%\ghost_type.exe" goto :files
del "%INSTALL_DIR%\ghost_type.exe"
if exist "%INSTALL_DIR%\ghost_type.exe" goto :running

:files
powershell -NoProfile -ExecutionPolicy Bypass -Command "$k=[Microsoft.Win32.Registry]::CurrentUser.OpenSubKey('Environment',$true); $p=[string]$k.GetValue('Path','','DoNotExpandEnvironmentNames'); $n=(($p -split ';') | Where-Object { $_ -and $_ -ne $env:INSTALL_DIR }) -join ';'; if ($n -ne $p) { $k.SetValue('Path',$n,'ExpandString') }; $s=New-Object -ComObject WScript.Shell; foreach ($f in 'Desktop','Programs') { $l=Join-Path ([Environment]::GetFolderPath($f)) 'Ghost Type.lnk'; if (Test-Path -LiteralPath $l) { Remove-Item -LiteralPath $l } }"
reg delete HKCU\Environment /v GHOST_TYPE_HOME /f >nul 2>nul
if exist "%INSTALL_DIR%\toolchain" rmdir /s /q "%INSTALL_DIR%\toolchain"
if exist "%INSTALL_DIR%\data" rmdir /s /q "%INSTALL_DIR%\data"
if exist "%INSTALL_DIR%\toolchain.zip" del "%INSTALL_DIR%\toolchain.zip"
if exist "%INSTALL_DIR%\sample.ipynb" del "%INSTALL_DIR%\sample.ipynb"

echo.
echo  Ghost Type is removed.
pause
rem Deletes the installed copy of this file; the folder goes too if it is empty.
if /i not "%~dp0"=="%INSTALL_DIR%\" exit /b 0
(goto) 2>nul & del "%~f0" & rmdir "%INSTALL_DIR%" 2>nul

:running
echo  Ghost Type is still open. Close it, then run this again.
pause
exit /b 1
