@echo off
setlocal EnableExtensions DisableDelayedExpansion
title Remove Ghost Type, Code and Novel
set "INSTALL_DIR=%LOCALAPPDATA%\ghost_type"

echo.
echo  This removes Ghost Type, Ghost Code and Ghost Novel, with their settings
echo  and the portable compiler. Everything you typed stays where it is.
echo.
choice /c YN /m " Remove them"
if errorlevel 2 exit /b 0
cd /d "%TEMP%"

for %%P in (ghost_type ghost_code ghost_novel) do if exist "%INSTALL_DIR%\%%P.exe" del "%INSTALL_DIR%\%%P.exe"
for %%P in (ghost_type ghost_code ghost_novel) do if exist "%INSTALL_DIR%\%%P.exe" goto :running

:files
del "%INSTALL_DIR%\ghost_type.exe"
if exist "%INSTALL_DIR%\ghost_type.exe" goto :running

:files
powershell -NoProfile -ExecutionPolicy Bypass -Command "$k=[Microsoft.Win32.Registry]::CurrentUser.OpenSubKey('Environment',$true); $p=[string]$k.GetValue('Path','','DoNotExpandEnvironmentNames'); $n=(($p -split ';') | Where-Object { $_ -and $_ -ne $env:INSTALL_DIR }) -join ';'; if ($n -ne $p) { $k.SetValue('Path',$n,'ExpandString') }; foreach ($n in 'Ghost Type','Ghost Code','Ghost Novel') { foreach ($f in 'Desktop','Programs') { $l=Join-Path ([Environment]::GetFolderPath($f)) ($n+'.lnk'); if (Test-Path -LiteralPath $l) { Remove-Item -LiteralPath $l } } }"
reg delete HKCU\Environment /v GHOST_TYPE_HOME /f >nul 2>nul
for %%F in (toolchain latex dictionary data data-code data-novel sample-code) do if exist "%INSTALL_DIR%\%%F" rmdir /s /q "%INSTALL_DIR%\%%F"
if exist "%INSTALL_DIR%\toolchain.zip" del "%INSTALL_DIR%\toolchain.zip"
if exist "%INSTALL_DIR%\sample.ipynb" del "%INSTALL_DIR%\sample.ipynb"
if exist "%INSTALL_DIR%\sample.pdf" del "%INSTALL_DIR%\sample.pdf"

echo.
echo  Ghost Type, Ghost Code and Ghost Novel are removed.
pause
rem Deletes the installed copy of this file; the folder goes too if it is empty.
if /i not "%~dp0"=="%INSTALL_DIR%\" exit /b 0
(goto) 2>nul & del "%~f0" & rmdir "%INSTALL_DIR%" 2>nul

:running
echo  One of the programs is still open. Close it, then run this again.
pause
exit /b 1
