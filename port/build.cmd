@echo off
rem Runs build.ps1 without changing the system's script policy. Usage: build [-Clean] [-Release] [-Test]
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0build.ps1" %*
