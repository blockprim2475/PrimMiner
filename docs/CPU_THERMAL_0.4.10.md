# PrimMiner 0.4.10-alpha — advisory CPU thermal telemetry

## Physical 0.4.9 reference (operator-reported)

Windows 11, NVIDIA GeForce GTX 1080 Ti, driver 560.94, High intensity,
five requested seconds per run. All tests ended at their configured cap.

| Cap | Workers | Verified digests | Full-loop H/s | Elapsed s | Peak GPU C | Peak GPU board W |
|---|---:|---:|---:|---:|---:|---:|
| Standard | 4 | 1,048,576 | 849,693.51 | 1.23 | 34 | 57.8 |
| Standard | 8 | 1,048,576 | 1,516,895.05 | 0.69 | 35 | 58.2 |
| Standard repeat | 4 | 1,048,576 | 812,616.16 | 1.29 | 35 | 58.2 |
| Extended | 4 | 4,194,304 | 853,066.00 | 4.92 | 38 | 58.5 |
| Extended | 8 | 4,194,304 | 1,621,837.99 | 2.59 | 39 | 60.7 |

All 11,534,336 monitored and 340 fixed preflight digests reportedly matched.
The duplicate message for the Standard repeat is counted once. Extended
eight-worker throughput was 90.1% greater than the Extended four-worker
sample. CPU temperature was not collected; sampled GPU temperatures are
not CPU thermal evidence. These are bounded offline diagnostics, not
live mining performance.

## Read-only CPU monitor

Hardware > **Start CPU monitor** explicitly starts polling the app-local
CLI `cpu-thermal` command. It is off by default, independent of GPU tests,
with one in-flight helper, a 3.5-second GUI process watchdog and a bounded
output buffer. It samples about once per second when the provider responds.
The CPU card reports the latest query time and highest reported physical
sensor, plus peak sampled temperature since enabling monitoring. CPU
sensor details shows the most recent full snapshot (individual labelled
sensors), and up to 60 timestamped query summaries. Query failures and
missing data display Unavailable, not zero; no polling at startup.

- Windows: optional local WMI `ROOT\LibreHardwareMonitor` Sensor provider
  if already running and available. Only CPU-parent temperature IDs and
  recognized physical sensor labels are accepted. AMD ambiguous/control
  values are displayed as control degrees, not die temperatures. Provider
  values lack a trustworthy freshness timestamp; a query time is not a
  reading time. No installation, driver, elevation, remote WMI, or use of
  generic ACPI zones as CPU package temperatures. Some provider versions
  do not expose this interface; in that case PrimMiner reports Unavailable.
- Linux: read-only hwmon `coretemp` (labelled Intel package/core sensors)
  and `k10temp` (labelled AMD Tdie/Tccd; Tctl labelled control value).
  Skip unrecognized sensors, invalid values and unreadable files. Zero,
  nonfinite and out-of-range readings do not become temperatures.
- macOS: documented Foundation system thermal state (Nominal/Fair/Serious/
  Critical) is a categorical system status, **not** a CPU Celsius value.
  CPU temperature remains Unavailable on macOS in this build.

There is no CPU temperature-based throttling, automatic shutdown or
configurable CPU thermal protection yet. CPU clocks/fans are unavailable.
Provider availability and readings need physical validation; no generic
CPU temperature threshold is assumed. Existing GPU-identity/thermal guard,
68-digest preflight, duration, worker and hash caps, full digest comparison
and no-network behavior are unchanged. Start conservatively; stop if the
host becomes unstable or unusually hot. CPU sensor polling may affect
diagnostic performance. Test throughput with monitoring off for comparable
prior baseline, and compare monitoring-on samples separately.

## Implementation references (reviewed December 2026)

- Microsoft documentation: https://learn.microsoft.com/en-us/windows-hardware/drivers/kernel/passive-and-active-cooling-modes
- LibreHardwareMonitor optional WMI schema: https://github.com/LibreHardwareMonitor/LibreHardwareMonitor/tree/v0.9.4/LibreHardwareMonitor/WMI (schema inspected, no recommendation to install that older version).
- Linux Intel: https://docs.kernel.org/hwmon/coretemp.html
- Linux AMD: https://docs.kernel.org/hwmon/k10temp.html
- Apple Foundation: https://developer.apple.com/documentation/Foundation/ProcessInfo/ThermalState-swift.enum

## Test gates

Pure fixtures validate WMI parent/type/identifier/label matching,
control-vs-physical values, malformed/missing data, and synthetic hwmon
directory parsing. The Qt smoke fixture checks header parsing, default-off
monitor and existing GPU-discovery controls. Native CI validates platform
compilation and offline suite, not physical CPU sensor availability.
Hardware test: launch app, start CPU monitor, wait for at least two query
results, open CPU sensor details and copy snapshot/history. Compare values
and labels to an independently trusted host monitor if available. A
provider reporting Unavailable is an expected result on unsupported hosts.
Test stop/restart and missing provider behavior before enabling future
thermal policies. Do not install or enable a privileged driver solely to
obtain a temperature reading.
