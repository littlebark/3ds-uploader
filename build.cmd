@echo off
rem Build helper for the locally installed devkitPro toolchain (C:\devkitPro)
set "DEVKITPRO=C:\devkitPro"
set "DEVKITARM=%DEVKITPRO%\devkitARM"
set "PATH=%DEVKITPRO%\tools\bin;%DEVKITARM%\bin;%PATH%"
make %*
