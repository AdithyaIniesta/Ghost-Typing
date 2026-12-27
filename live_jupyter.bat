@echo off
setlocal EnableExtensions DisableDelayedExpansion
title Ghost Type - live updates in Jupyter

echo.
echo  Live updates in Jupyter
echo  -----------------------
echo.
echo  This adds the free add-on "Jupyter Collaboration" to your JupyterLab,
echo  so an open notebook follows what you type in Ghost Type.
echo.

rem Look for the Python that runs JupyterLab: on the PATH first, then Anaconda.
set "PY="
call :try python
call :try py
call :try "%USERPROFILE%\anaconda3\python.exe"
call :try "%USERPROFILE%\miniconda3\python.exe"
call :try "%LOCALAPPDATA%\anaconda3\python.exe"
call :try "%LOCALAPPDATA%\miniconda3\python.exe"
call :try "%ProgramData%\anaconda3\python.exe"
call :try "%ProgramData%\miniconda3\python.exe"
if defined PY goto found

echo  JupyterLab wasn't found on this PC.
echo.
echo  If you use a virtual environment, activate it and run this file from there.
echo  Otherwise install JupyterLab first:  python -m pip install jupyterlab
goto failed

:found
echo  Found JupyterLab. Adding the add-on. This takes about a minute.
echo.
%PY% -m pip install --disable-pip-version-check jupyter-collaboration
if errorlevel 1 goto pipfailed
%PY% -c "import jupyter_server_ydoc"
if errorlevel 1 goto pipfailed
echo.
echo  Done. Close JupyterLab if it is running, and start it again.
echo  Then open your typed notebook in JupyterLab and type in Ghost Type.
echo.
if /i not "%~1"=="/quiet" pause
exit /b 0

:pipfailed
echo.
echo  The add-on couldn't be installed. The lines above say why.
echo  An office network that blocks downloads is a common reason.

:failed
echo.
if /i not "%~1"=="/quiet" pause
exit /b 1

:try
if defined PY exit /b 0
%1 -c "import jupyterlab" >nul 2>nul
if errorlevel 1 exit /b 0
set PY=%1
exit /b 0
