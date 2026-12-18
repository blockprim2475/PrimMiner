# PrimMiner 0.4.3-alpha — local hardware inventory

PrimMiner is a standalone desktop application. PrimMiner Fleet is a separate
planned commercial product. This desktop build does not scan hosts/networks,
discover network ASICs, provide remote controls or manage warehouses.

* Read-only aggregate CPU utilization is sampled once per second with OS
  counters: GetSystemTimes on Windows (kernel includes idle), Mach host CPU
  counters on macOS, /proc/stat on Linux (iowait treated as idle; guest time
  not counted twice). Invalid, reset, or unavailable counters display no value.
  These are host-reported values, not PrimMiner's own process utilization,
  and on Windows systems with multiple processor groups may be group-limited.
* The Hardware page reports CPU architecture, detected logical worker count
  and the maximum supported CPU test workers (up to 32).
* Select Discover local GPUs to launch the bundled CLI's `gpu-inventory`
  operation in a separate child process. The UI times out after ten seconds
  and terminates a stuck helper. There is no driver query on application
  startup. Querying the system OpenCL loader is optional; no context, kernel,
  GPU work, wallet, network connection or mining job is created.
* The inspection helper resolves OpenCL from Windows System32, the macOS
  system framework, or the Linux system dynamic loader. It enumerates at
  most 32 platforms and 64 GPU entries with a bounded output size. On Apple
  platforms, OpenCL is a legacy compatibility discovery path; Metal discovery
  and computation are not implemented. Driver entries may represent duplicate
  physical devices. An absent or incomplete result is not evidence that no
  physical GPU is installed. Reported global memory may be shared system
  memory; it is not necessarily dedicated VRAM. No GPU hashrate is estimated.
* CPU/GPU temperature, fan and power monitoring, thermal safeguards, GPU
  kernels and ASIC device control remain pending. Only the existing bounded
  CPU hashing test and operator-attested one-share testnet pilot are available.

Deterministic tests simulate three GPU entries across two platforms, missing
metadata, absent runtime/platform, no GPU, a platform failure and oversized
counts. CPU tests cover counter parsing and deltas. Windows CI includes the
packaged hardware query smoke test; absence of the OpenCL runtime is a valid
outcome. Driver-specific GPU discovery requires validation on actual devices.
Native Windows/macOS/Linux package status must be verified individually.

API notes:
- https://registry.khronos.org/OpenCL/specs/unified/refpages/man/html/clGetDeviceIDs.html
- https://registry.khronos.org/OpenCL/specs/unified/refpages/man/html/clGetDeviceInfo.html
- https://learn.microsoft.com/en-us/windows/win32/api/processthreadsapi/nf-processthreadsapi-getsystemtimes
