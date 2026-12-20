@echo off
setlocal
echo PrimMiner - local variable-job GPU pilot diagnostic
echo GPU entry 1 only. No public pool, payout wallet, or rewards.
echo Close PrimMiner and other GPU workloads before running.
echo Exact NVIDIA sensor identity and a valid temperature below 75 C are required.
echo This is not a hardware safety guarantee.
choice /C YN /N /M "Run the bounded variable-job test on GPU entry 1? [Y/N] "
if not "%ERRORLEVEL%"=="1" exit /b 0
"%~dp0diagnostics\primminer-testnet\primminer-testnet.exe" gpu-pilot-fixture --core "%~dp0primminer-cli.exe" --gpu-index 1 --confirm-gpu
set "result=%ERRORLEVEL%"
echo.
echo Diagnostic exit code: %result%
pause
exit /b %result%
