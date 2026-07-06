# Windows Process Monitor & Self-Healing Daemon

A system-level C++ background service that polls Windows processes via the
Win32 API, logs CPU/memory telemetry to CSV, and automatically restarts or
terminates processes that show signs of a memory leak, a CPU spike, or
become unresponsive — a simplified model of autonomous endpoint management.

**Verified:** this code cross-compiles cleanly to a working Windows PE32+
executable with zero warnings (`x86_64-w64-mingw32-g++ -std=c++17 -Wall
-Wextra`). It hasn't been run against live Windows processes yet — do that
as your first step after cloning (see Quickstart below).

## Architecture

```
include/ProcessMonitor.h   → process enumeration + telemetry reads
include/SelfHealing.h      → anomaly detection + restart/terminate logic
include/Logger.h           → thread-safe CSV logger
src/*.cpp                  → implementations
src/main.cpp               → polling loop, CLI args, wiring
scripts/visualize.py       → plots CPU/memory trends + healing events from CSV logs
CMakeLists.txt             → Windows-only CMake build (MSVC or MinGW-w64)
```

### How it works

1. **Enumeration** — `CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, ...)` +
   `Process32FirstW`/`NextW` walk the running process list each poll.
2. **Telemetry** — for each matched process:
   - Memory: `OpenProcess` (`PROCESS_QUERY_INFORMATION | PROCESS_VM_READ`)
     + `GetProcessMemoryInfo` (Psapi) → working-set size in MB.
   - CPU%: `GetProcessTimes` kernel+user time deltas between two polls,
     normalized by wall-clock elapsed time and core count.
3. **Anomaly detection** (`SelfHealing::Classify`):
   - **Memory leak** — average growth across a rolling window of samples
     exceeds a configurable MB/sample threshold.
   - **CPU spike** — N consecutive samples above a CPU% threshold (avoids
     reacting to normal short bursts).
   - **Unresponsive** — `EnumWindows` + `IsHungAppWindow` detects a hung
     top-level window owned by the process.
4. **Self-healing** (`SelfHealing::Heal`):
   - `TerminateProcess` ends the offending process.
   - If the original executable path was captured (via
     `QueryFullProcessImageNameW`) before termination, `CreateProcessW`
     relaunches it — the "restart" path. Otherwise it's a terminate-only
     action.
   - A fixed protected list (`explorer.exe`, `lsass.exe`, `csrss.exe`, …)
     is never auto-terminated, regardless of thresholds.
5. **Logging** — every poll appends a row to `telemetry.csv`; every
   healing action appends a row to `telemetry_healing.csv`.

## Quickstart (Windows)

**Requires Windows + a C++17 compiler.** This will NOT build on macOS/Linux
without a Windows cross-toolchain (see Verification below for how it was
checked).

### Option A — Visual Studio
```powershell
git clone <this-repo>
cd windows-process-monitor
cmake -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
.\build\Release\ProcessMonitor.exe --watch notepad.exe,chrome.exe --interval 1000
```

### Option B — MinGW-w64 (e.g. via MSYS2)
```bash
cmake -B build -G "MinGW Makefiles"
cmake --build build
./build/ProcessMonitor.exe --watch notepad.exe --interval 1000
```

### CLI options
| Flag | Description | Default |
|------|-------------|---------|
| `--interval <ms>` | Poll interval in milliseconds | `2000` |
| `--watch <a,b,c>` | Comma-separated process names to monitor + self-heal. Omit to log telemetry for *all* visible processes (read-only — self-healing is disabled without an explicit watch list). | none |

### Visualizing results
```bash
pip install pandas matplotlib
python scripts/visualize.py --telemetry telemetry.csv --healing telemetry_healing.csv
```
Generates one PNG per watched process under `plots/`, with anomaly points
marked in red and healing actions marked as vertical dashed lines.

## Verification

Since this environment doesn't have a Windows host to run the binary
against live processes, the code was verified the strongest way available
here: **cross-compiled for real** with `x86_64-w64-mingw32-g++` (MinGW-w64,
GCC 13), producing a genuine `PE32+ x86-64` Windows executable with zero
compiler warnings under `-Wall -Wextra -std=c++17`. This catches real
syntax/type/linkage errors (wrong Win32 signatures, missing `psapi`/`user32`
links, etc.) — it does **not** confirm runtime behavior against real
processes, which only Windows can do. Test it against real workloads next:
try `--watch notepad.exe` and intentionally leak memory in a small test app
to confirm detection + restart fires as expected.

## Tech stack

C++17 · Win32 API (Toolhelp32, Psapi, Process/Thread APIs, User32) · CMake ·
Python (pandas, Matplotlib) for offline visualization
