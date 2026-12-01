@echo off
REM localHeart : compilation du plugin VST3 pour Windows
REM Il faut avoir installé :
REM   - Visual Studio 2022 Build Tools (charge de travail "Développement Desktop en C++")
REM   - CMake  (https://cmake.org/download/)
REM   - Git    (https://git-scm.com/download/win)
REM Puis double-clic sur ce fichier, ou lance-le depuis une invite de commande.

cd /d "%~dp0"

cmake -S . -B build -G "Visual Studio 17 2022" -A x64
if errorlevel 1 goto :error

cmake --build build --config Release --target localHeart_VST3
if errorlevel 1 goto :error

echo.
echo =============================================================
echo  Plugin compile :
echo    %~dp0build\localHeart_artefacts\Release\VST3\localHeart.vst3
echo.
echo  Copie ce dossier localHeart.vst3 dans :
echo    C:\Program Files\Common Files\VST3
echo  puis relance FL Studio (Options ^> Manage plugins ^> Find plugins).
echo =============================================================
pause
exit /b 0

:error
echo.
echo La compilation a echoue. Envoie le message d'erreur ci-dessus.
pause
exit /b 1
