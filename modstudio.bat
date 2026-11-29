@echo off
rem Hitz Mod Studio: edit teams and players of recomp mods in the browser (local only).
pushd "%~dp0"
if exist ".venv\Scripts\python.exe" (set "PY=.venv\Scripts\python.exe") else (set "PY=python")
"%PY%" scripts\modstudio\server.py %*
popd
