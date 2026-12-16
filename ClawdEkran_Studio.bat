@echo off
title Clawd Ekran Studio
cd /d "%~dp0"
powershell -NoProfile -Command "$u='http://127.0.0.1:8765'; try { $null = Invoke-WebRequest -UseBasicParsing -Uri \"$u/api/state\" -TimeoutSec 1; Start-Process $u } catch { Start-Process 'python' -ArgumentList 'bridge/kopru.py','--auto','--open-studio' }"
