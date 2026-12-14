@echo off
setlocal DisableDelayedExpansion
set "renderer="
if not "%~3"=="" goto usage
if not defined LOCALAPPDATA (
    echo LOCALAPPDATA is unavailable. 1>&2
    exit /b 2
)
set "profile=%LOCALAPPDATA%\OpenSWIV3D\SWIV.CFG"
if "%~1"=="" goto last
set "game=%~f1"
if not exist "%game%\GLOBAL.BD" if not exist "%game%\GAMEDATA\GLOBAL.BD" goto data
if not exist "%~dp0swiv3d_player.exe" goto package
if not exist "%~dp0swiv3d_smacker.dll" goto package
if "%~2"=="" goto play
if not exist "%~f2" (
    echo Cannot find the supplied CD cue file. 1>&2
    exit /b 2
)
"%~dp0swiv3d_player.exe" "%game%\." --frontend %renderer% --remember-install --profile "%profile%" --cd-cue "%~f2"
exit /b %errorlevel%

:play
"%~dp0swiv3d_player.exe" "%game%\." --frontend %renderer% --remember-install --profile "%profile%"
exit /b %errorlevel%

:last
if not exist "%LOCALAPPDATA%\OpenSWIV3D\installation.txt" goto usage
if not exist "%~dp0swiv3d_player.exe" goto package
if not exist "%~dp0swiv3d_smacker.dll" goto package
"%~dp0swiv3d_player.exe" --last-install --frontend %renderer% --profile "%profile%"
exit /b %errorlevel%

:data
echo Choose the installed game folder or the disc folder containing GAMEDATA and ANIMS. 1>&2
exit /b 2

:package
echo Extract the whole Windows ZIP so the player and decoder DLL are beside Play.cmd. 1>&2
exit /b 2

:usage
echo Usage: Play.cmd "original game directory" ["optional CD cue file"] 1>&2
exit /b 2
