@echo off
setlocal EnableExtensions DisableDelayedExpansion
title Ghost Type, Code, Novel and Grab installer

rem ---------------------------------------------------------------------------
rem Double-click this file. It builds Ghost Type, Ghost Code, Ghost Novel and
rem Ghost Grab and installs them for your Windows user. No administrator rights are needed.
rem
rem It uses Visual Studio or MinGW if you have them. If not, it downloads a
rem portable compiler (GCC, CMake and Ninja in one zip, checked by SHA-256).
rem Options: /quiet   don't open the program or wait for a key at the end
rem ---------------------------------------------------------------------------

set "SOURCE_DIR=%~dp0"
set "SOURCE_DIR=%SOURCE_DIR:~0,-1%"
set "BUILD_ROOT=%SOURCE_DIR%\build"
set "INSTALL_DIR=%LOCALAPPDATA%\ghost_type"
set "TOOLCHAIN_DIR=%INSTALL_DIR%\toolchain"
set "TOOLCHAIN_ZIP=%INSTALL_DIR%\toolchain.zip"
set "TOOLCHAIN_URL=https://github.com/brechtsanders/winlibs_mingw/releases/download/16.2.0posix-23.1.3-14.0.0-ucrt-r3/winlibs-x86_64-posix-seh-gcc-16.2.0-mingw-w64ucrt-14.0.0-r3.zip"
set "TOOLCHAIN_SHA256=3c69305081e4a647144339a936244fcf7d3d9e558319e1ad7be2cd2886d4b6a1"
set "ENGINE_URL=https://github.com/tectonic-typesetting/tectonic/releases/download/tectonic@0.16.9/tectonic-0.16.9-x86_64-pc-windows-msvc.zip"
set "ENGINE_SHA256=131a24604785a9600989a3d91225f597df52ac06f00aeffe86fd529f99ee5cdd"
set "ENGINE_ZIP=%INSTALL_DIR%\engine.zip"
set "BUILT_DIR="
set "QUIET="
if /i "%~1"=="/quiet" set "QUIET=1"

echo.
echo  Ghost Type, Ghost Code, Ghost Novel and Ghost Grab
echo  --------------------------------------------------
echo.

if not exist "%SOURCE_DIR%\CMakeLists.txt" goto :not_extracted
if not defined LOCALAPPDATA goto :no_appdata
if not exist "%INSTALL_DIR%" mkdir "%INSTALL_DIR%"
if not exist "%INSTALL_DIR%" goto :cannot_write

call :find_tools
if defined HAVE_MSVC call :build_msvc
if defined BUILT_DIR goto :install
if defined HAVE_MINGW call :build_mingw
if defined BUILT_DIR goto :install

echo  [1/3] No ready-to-use C++ compiler was found on this PC.
echo        A portable one will be used. It doesn't change your system.
call :get_toolchain
if errorlevel 1 goto :no_toolchain
call :build_portable
if not defined BUILT_DIR goto :build_failed

:install
echo  [3/3] Installing to "%INSTALL_DIR%"
copy /y "%BUILT_DIR%\ghost_type.exe" "%INSTALL_DIR%\ghost_type.exe" >nul
if errorlevel 1 goto :copy_failed
copy /y "%BUILT_DIR%\ghost_code.exe" "%INSTALL_DIR%\ghost_code.exe" >nul
if errorlevel 1 goto :copy_failed
copy /y "%BUILT_DIR%\ghost_novel.exe" "%INSTALL_DIR%\ghost_novel.exe" >nul
if errorlevel 1 goto :copy_failed
copy /y "%BUILT_DIR%\ghost_grab.exe" "%INSTALL_DIR%\ghost_grab.exe" >nul
if errorlevel 1 goto :copy_failed
copy /y "%SOURCE_DIR%\examples\sample.ipynb" "%INSTALL_DIR%\sample.ipynb" >nul
copy /y "%SOURCE_DIR%\examples\sample.pdf" "%INSTALL_DIR%\sample.pdf" >nul
xcopy /e /i /y /q "%SOURCE_DIR%\examples\sample-code" "%INSTALL_DIR%\sample-code" >nul
xcopy /e /i /y /q "%SOURCE_DIR%\novel\latex" "%INSTALL_DIR%\latex" >nul
xcopy /e /i /y /q "%SOURCE_DIR%\novel\dictionary" "%INSTALL_DIR%\dictionary" >nul
copy /y "%SOURCE_DIR%\uninstall.bat" "%INSTALL_DIR%\uninstall.bat" >nul

"%INSTALL_DIR%\ghost_type.exe" --version >nul
if errorlevel 1 goto :does_not_run
"%INSTALL_DIR%\ghost_code.exe" --version >nul
if errorlevel 1 goto :does_not_run
"%INSTALL_DIR%\ghost_novel.exe" --version >nul
if errorlevel 1 goto :does_not_run
"%INSTALL_DIR%\ghost_grab.exe" --version >nul
if errorlevel 1 goto :does_not_run
call :get_engine

call :add_to_path
call :make_shortcuts

echo.
echo  Done. Four programs are installed:
echo.
echo    Ghost Type    Jupyter notebooks       ghost_type my_notebook.ipynb
echo    Ghost Code    folders of code         ghost_code C:\code\ORB_SLAM3
echo    Ghost Novel   PDF novels to LaTeX     ghost_novel my_novel.pdf
echo    Ghost Grab    code from AI Mode       ghost_grab my_code.py
echo.
echo    Start them from the desktop or the Start menu, or in a new terminal.
echo.
if defined QUIET exit /b 0
pause
exit /b 0


rem ---------------------------------------------------------------------------
rem Looks for cmake with MSVC, and cmake with MinGW
rem ---------------------------------------------------------------------------
:find_tools
set "HAVE_MSVC="
set "HAVE_MINGW="
set "VS_PATH="
set "CMAKE_EXE="
for /f "delims=" %%I in ('where cmake.exe 2^>nul') do if not defined CMAKE_EXE set "CMAKE_EXE=%%I"

set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" goto :find_mingw
for /f "usebackq delims=" %%I in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VS_PATH=%%I"
if not defined VS_PATH goto :find_mingw
set "VS_CMAKE=%VS_PATH%\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
if exist "%VS_CMAKE%" set "CMAKE_EXE=%VS_CMAKE%"
if defined CMAKE_EXE set "HAVE_MSVC=1"

:find_mingw
if not defined CMAKE_EXE exit /b 0
where g++.exe >nul 2>nul
if errorlevel 1 exit /b 0
where mingw32-make.exe >nul 2>nul
if errorlevel 1 exit /b 0
set "HAVE_MINGW=1"
exit /b 0


rem ---------------------------------------------------------------------------
rem Builds. Each sets BUILT_DIR when it works; if not, the next one is tried.
rem ---------------------------------------------------------------------------
:build_msvc
echo  [1/3] Found Visual Studio C++ tools.
echo  [2/3] Building. This takes two or three minutes.
set "BUILD_DIR=%BUILD_ROOT%\msvc"
call :clean_build
"%CMAKE_EXE%" -S "%SOURCE_DIR%" -B "%BUILD_DIR%" -A x64 >"%BUILD_ROOT%\install.log" 2>&1
if errorlevel 1 goto :build_msvc_failed
"%CMAKE_EXE%" --build "%BUILD_DIR%" --config Release --parallel >>"%BUILD_ROOT%\install.log" 2>&1
if errorlevel 1 goto :build_msvc_failed
if exist "%BUILD_DIR%\Release\ghost_grab.exe" set "BUILT_DIR=%BUILD_DIR%\Release"
exit /b 0
:build_msvc_failed
echo        That didn't work with Visual Studio. Trying another compiler.
exit /b 0

:build_mingw
echo  [1/3] Found MinGW g++.
echo  [2/3] Building. This takes two or three minutes.
set "BUILD_DIR=%BUILD_ROOT%\mingw"
call :clean_build
"%CMAKE_EXE%" -S "%SOURCE_DIR%" -B "%BUILD_DIR%" -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=g++ >"%BUILD_ROOT%\install.log" 2>&1
if errorlevel 1 goto :build_mingw_failed
"%CMAKE_EXE%" --build "%BUILD_DIR%" --parallel 4 >>"%BUILD_ROOT%\install.log" 2>&1
if errorlevel 1 goto :build_mingw_failed
if exist "%BUILD_DIR%\ghost_grab.exe" set "BUILT_DIR=%BUILD_DIR%"
exit /b 0
:build_mingw_failed
echo        That didn't work with the installed MinGW. Trying another compiler.
exit /b 0

:build_portable
echo  [2/3] Building. This takes two or three minutes.
set "BUILD_DIR=%BUILD_ROOT%\portable"
call :clean_build
set "TOOL_BIN=%TOOLCHAIN_DIR%\mingw64\bin"
set "PATH=%TOOL_BIN%;%PATH%"
"%TOOL_BIN%\cmake.exe" -S "%SOURCE_DIR%" -B "%BUILD_DIR%" -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_MAKE_PROGRAM=%TOOL_BIN%\ninja.exe" "-DCMAKE_CXX_COMPILER=%TOOL_BIN%\g++.exe" >"%BUILD_ROOT%\install.log" 2>&1
if errorlevel 1 exit /b 0
"%TOOL_BIN%\cmake.exe" --build "%BUILD_DIR%" >>"%BUILD_ROOT%\install.log" 2>&1
if errorlevel 1 exit /b 0
if exist "%BUILD_DIR%\ghost_grab.exe" set "BUILT_DIR=%BUILD_DIR%"
exit /b 0

:clean_build
if exist "%BUILD_DIR%" rmdir /s /q "%BUILD_DIR%"
if not exist "%BUILD_ROOT%" mkdir "%BUILD_ROOT%"
exit /b 0


rem ---------------------------------------------------------------------------
rem Portable compiler: download, check, unpack. Kept for later rebuilds.
rem ---------------------------------------------------------------------------
:get_toolchain
if exist "%TOOLCHAIN_DIR%\ready.txt" exit /b 0
if exist "%TOOLCHAIN_DIR%" rmdir /s /q "%TOOLCHAIN_DIR%"
echo        Downloading 264 MB. It needs about 1.3 GB of free disk space.
rem Certificate checks are off because office networks often break them.
rem The SHA-256 check below still rejects any file that isn't the exact original.
curl.exe --insecure --ssl-no-revoke -L --fail --retry 3 --progress-bar -o "%TOOLCHAIN_ZIP%" "%TOOLCHAIN_URL%"
if errorlevel 1 exit /b 1
echo        Checking the download.
certutil -hashfile "%TOOLCHAIN_ZIP%" SHA256 | findstr /i "%TOOLCHAIN_SHA256%" >nul
if errorlevel 1 goto :bad_checksum
echo        Unpacking. This can take a few minutes.
mkdir "%TOOLCHAIN_DIR%"
"%SystemRoot%\System32\tar.exe" -xf "%TOOLCHAIN_ZIP%" -C "%TOOLCHAIN_DIR%"
if errorlevel 1 exit /b 1
if not exist "%TOOLCHAIN_DIR%\mingw64\bin\g++.exe" exit /b 1
del "%TOOLCHAIN_ZIP%"
echo ready>"%TOOLCHAIN_DIR%\ready.txt"
exit /b 0
:bad_checksum
del "%TOOLCHAIN_ZIP%"
echo        The download is damaged or was changed on the way, so it was deleted.
exit /b 1


rem ---------------------------------------------------------------------------
rem LaTeX engine for Ghost Novel (Tectonic, a single program). The LaTeX files
rem and fonts it needs are in this project, so Render works offline.
rem ---------------------------------------------------------------------------
:get_engine
if exist "%INSTALL_DIR%\latex\tectonic.exe" exit /b 0
echo        Downloading the LaTeX engine for Ghost Novel, 20 MB.
curl.exe --insecure --ssl-no-revoke -L --fail --retry 3 --progress-bar -o "%ENGINE_ZIP%" "%ENGINE_URL%"
if errorlevel 1 goto :no_engine
certutil -hashfile "%ENGINE_ZIP%" SHA256 | findstr /i "%ENGINE_SHA256%" >nul
if errorlevel 1 goto :no_engine
"%SystemRoot%\System32\tar.exe" -xf "%ENGINE_ZIP%" -C "%INSTALL_DIR%\latex"
if errorlevel 1 goto :no_engine
if not exist "%INSTALL_DIR%\latex\tectonic.exe" goto :no_engine
del "%ENGINE_ZIP%"
exit /b 0
:no_engine
if exist "%ENGINE_ZIP%" del "%ENGINE_ZIP%"
echo        Note: The LaTeX engine couldn't be downloaded. Everything works except
echo        Render in Ghost Novel. Run install.bat again later to add it.
exit /b 0


rem ---------------------------------------------------------------------------
rem PATH is edited in the registry because setx cuts it off at 1024 letters.
rem setx then stores GHOST_TYPE_HOME, which also tells Windows to reload it.
rem ---------------------------------------------------------------------------
:add_to_path
powershell -NoProfile -ExecutionPolicy Bypass -Command "$k=[Microsoft.Win32.Registry]::CurrentUser.OpenSubKey('Environment',$true); $p=[string]$k.GetValue('Path','','DoNotExpandEnvironmentNames'); if (($p -split ';') -notcontains $env:INSTALL_DIR) { $k.SetValue('Path',($p.TrimEnd(';')+';'+$env:INSTALL_DIR).TrimStart(';'),'ExpandString') }"
if errorlevel 1 echo        Note: PATH couldn't be changed. The shortcuts still work.
setx GHOST_TYPE_HOME "%INSTALL_DIR%" >nul
exit /b 0

:make_shortcuts
powershell -NoProfile -ExecutionPolicy Bypass -Command "$ErrorActionPreference='Stop'; $s=New-Object -ComObject WScript.Shell; foreach ($p in @('Ghost Type','ghost_type'),@('Ghost Code','ghost_code'),@('Ghost Novel','ghost_novel'),@('Ghost Grab','ghost_grab')) { foreach ($f in 'Desktop','Programs') { $l=$s.CreateShortcut((Join-Path ([Environment]::GetFolderPath($f)) ($p[0]+'.lnk'))); $l.TargetPath=Join-Path $env:INSTALL_DIR ($p[1]+'.exe'); $l.WorkingDirectory=$env:INSTALL_DIR; $l.Save() } }"
if errorlevel 1 echo        Note: The shortcuts couldn't be made. Start the programs from "%INSTALL_DIR%".
exit /b 0


rem ---------------------------------------------------------------------------
rem Problems, each with what to do next
rem ---------------------------------------------------------------------------
:not_extracted
echo  The other project files aren't next to this one.
echo  If you opened install.bat inside the zip, close it, right-click the zip,
echo  choose "Extract All", and run install.bat from the extracted folder.
goto :failed

:no_appdata
echo  Windows didn't say where your app data folder is (LOCALAPPDATA is empty).
goto :failed

:cannot_write
echo  This folder can't be created: "%INSTALL_DIR%"
goto :failed

:no_toolchain
echo.
echo  The portable compiler couldn't be set up. Check the internet connection
echo  and the free disk space, then run install.bat again.
echo.
echo  If your network blocks GitHub downloads, install one of these yourself
echo  and run install.bat again:
echo    Visual Studio Build Tools, with "Desktop development with C++"
echo      https://visualstudio.microsoft.com/downloads/
echo    or CMake and MinGW-w64
echo      https://cmake.org/download/   https://winlibs.com/
goto :failed

:build_failed
echo.
echo  The build failed. The end of the log:
echo.
powershell -NoProfile -Command "Get-Content -LiteralPath (Join-Path $env:BUILD_ROOT 'install.log') -Tail 25"
echo.
echo  The whole log: "%BUILD_ROOT%\install.log"
goto :failed

:copy_failed
echo  A program couldn't be replaced. Close all Ghost windows, then run this again.
goto :failed

:does_not_run
echo  The programs were built, but Windows or your antivirus didn't let one start.
echo  They are in "%INSTALL_DIR%"
goto :failed

:failed
echo.
echo  Nothing was installed.
echo.
if not defined QUIET pause
exit /b 1
