@echo off
powershell -NoExit -ExecutionPolicy Bypass -File "%~dp0start_coop_host_server.ps1" %*
