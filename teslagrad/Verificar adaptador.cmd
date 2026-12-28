@echo off
setlocal
cd /d "%~dp0" || exit /b 1
chcp 65001 >nul
powershell.exe -NoProfile -NonInteractive -Command "$ErrorActionPreference='Stop';$bad=0;$n=0;foreach($line in [IO.File]::ReadLines((Join-Path (Get-Location) 'archivos.sha256'),[Text.Encoding]::UTF8)){$file=$line.Substring(66);$n++;if(!(Test-Path -LiteralPath $file -PathType Leaf) -or (Get-FileHash -Algorithm SHA256 -LiteralPath $file).Hash -ne $line.Substring(0,64)){Write-Host 'Revisar' $file;$bad++}};Write-Host $n 'archivos verificados, fallos' $bad;if($bad){exit 1}"
set "RC=%ERRORLEVEL%"
pause
exit /b %RC%
