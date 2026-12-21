# Windows 11 x64 portable build (0.4.14-alpha)

**This is the build source, not the portable executable.** The actual
`PrimMiner.exe` requires a native Windows MSVC/Qt build. Build only in a private
development repository or on an authorized Windows machine; public release is
not part of this workflow. The Qt shell includes the bounded offline CPU session, local hardware discovery, verified bounded GPU diagnostic and benchmark, benchmark and explicit testnet diagnostics; it is not the full production dashboard shown by the design preview.

## Preferred: private GitHub Actions

1. Commit this source tree (including hidden `.github`) to the root of a dedicated
   private PrimMiner repository. Do not add secrets or wallet information.
2. In **Actions**, select **PrimMiner Windows x64 portable (internal dev)** and
   click **Run workflow** on the branch containing the workflow. GitHub Actions
   may use account minutes or incur charges depending on your plan.
3. A successful run builds the desktop and CLI, executes the existing vector, GPU kernel CPU-shim
   and loopback tests, deploys runtime dependencies, and runs an offline CPU
   benchmark from the packaged executable plus a headless Qt startup/benchmark
   test, an explicit CPU session Start/Stop smoke test, the Hardware-page driver query, a packaged protocol helper loopback test, and a diagnostic UI startup check. If any step fails it does not upload a successful artifact.
4. Download the artifact named **PrimMiner-0.4.14-alpha-Windows-x64-Portable**.
   The outer GitHub artifact contains the portable ZIP and its SHA256 checksum.
   Extract the inner portable ZIP and launch PrimMiner.exe. Keep the DLLs and
   plugin directories together. Actual graphical interaction on your Windows PC
   remains to be checked; the headless smoke test is not a visual test.

## Alternative: build on your own Windows 11 machine

Prerequisites: Visual Studio 2022 Build Tools with Desktop development with C++
workload, MSVC x64 Qt 6.5+ kit (tested workflow target: 6.8.3), CMake 3.21+,
Python 3.12 with PyInstaller 6.22.3 installed and a bootstrapped vcpkg installation, plus disk space and internet
for dependencies. Use matching x64 architectures. Use a trusted Windows
PowerShell environment; no changes to execution policy are required by the
script. If device policy blocks scripts ask your system administrator.

Open PowerShell in the extracted source directory, substituting your paths:

```powershell
.\scripts\build-windows-portable.ps1 -QtRoot 'C:\Qt\6.8.3\msvc2022_64' -VcpkgRoot 'C:\vcpkg'
```

The result is `dist\PrimMiner-0.4.14-alpha-Windows-x64-Portable.zip` and its SHA256
checksum, but only if all required tests complete. Check the actual workflow result for this alpha before using the executable. No real pool connections occur in CI.

## Reference documentation

- Qt deployment: https://doc.qt.io/qt-6/windows-deployment.html
- CMake/vcpkg integration: https://learn.microsoft.com/en-us/vcpkg/users/buildsystems/cmake-integration/
- aqt installer: https://aqtinstall.readthedocs.io/en/stable/
- GitHub-hosted runners: https://docs.github.com/en/actions/reference/runners/github-hosted-runners

The package is for internal testing. Qt/OpenSSL/MSVC redistribution terms,
formal project licensing and signing must be reviewed before public release.
