# Third-party parts

None of these files are stored in this repository. `tools/get_driver.ps1` downloads them from the official releases.

| Part | Where it goes | License | Source |
|---|---|---|---|
| PawnIO 2.2.0 installer | shipped unmodified inside the Monitor PK installer; its text allows redistribution of the unmodified installer | driver source: GPL-2.0-or-later with an exception for programs that only use its device interface | https://github.com/namazso/PawnIO.Setup, https://github.com/namazso/PawnIO |
| PawnIO modules 0.2.12: `IntelMSR`, `AMDFamily17`, `AMDFamily10` | signed binaries embedded unmodified in `MonitorPK.exe` | LGPL-2.1-or-later | https://github.com/namazso/PawnIO.Modules |

The AMD temperature offsets follow the published behaviour of Linux `k10temp` and LibreHardwareMonitor; no code was copied.
