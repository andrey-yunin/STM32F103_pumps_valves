# DDS-240 shared documentation pointer

This project uses the shared DDS-240 documentation folder from the STM32CubeIDE
workspace instead of keeping a local copy of ecosystem documents.

## Shared documentation

Common documentation root:

```text
/home/andrey/STM32CubeIDE/workspace_1.19.0/DDS-240_readme
```

Ecosystem documentation:

```text
/home/andrey/STM32CubeIDE/workspace_1.19.0/DDS-240_readme/DDS-240_eko_system
```

Fluidics executor documentation:

```text
/home/andrey/STM32CubeIDE/workspace_1.19.0/DDS-240_readme/DDS-240_eko_system/Fluid
```

## Key entry points

Current checkpoint (2026-10-09, end of session): normal firmware is restored
from `715bee3` with all fault-injection hooks disabled. Full Debug build and
CubeProgrammer download verification passed; reset/run followed by F001 returned
node `0x30`, UID `56FF65065050654812312067`. No firmware source change remains.

F17 is PARTIAL: HOST 4/4 passed; the Fluidics yielding-stall case confirmed
three missed heartbeats, supervisor Error_Handler and output ODR LOW. A separate
run confirmed a fresh IWDG reset and F001 recovery. CAN yielding stall,
Dispatcher yielding stall and CAN busy-loop remain pending. Debug detach was
followed by a missing CAN reply; normal reprogramming restored communication.
Clearing the prior debug freeze setting was not independently verified.

F01, F09–F11 and F15–F17 remain PARTIAL; F12–F14 passed on HOST.
F18–F21 have not run. Physical testing is limited to fans on channels 0/1;
other channels, valves and exact electrical OFF timing remain unverified.
Release is deferred. Resume from the shared next-session document and rev2
plan; do not repeat completed tests without a reason.

PB4 (`CAN_STB`) remains LOW during normal operation and safe-off. SWD is
preserved; STB is not a load output. U01–U11 Debug and D03/D04 code is retained.
Shared reports remain outside Git; their checkpoint hashes are recorded in
[session manifest](session_20261009.json). This is a documentation checkpoint,
not a new firmware revision or full acceptance claim.

- [Fluidics next session](../../DDS-240_readme/DDS-240_eko_system/Fluid/NEXT_SESSION_PROMPT.md)
- [Unification matrix](../../DDS-240_readme/DDS-240_eko_system/Fluid/FLUIDICS_HC_THERMO_UNIFICATION_MATRIX.md)
- [Test program F01-F21](../../DDS-240_readme/DDS-240_eko_system/Fluid/FLUIDICS_EXECUTOR_TEST_PLAN.md)
- [Test results report](../../DDS-240_readme/DDS-240_eko_system/Fluid/FLUIDICS_UNIFICATION_TEST_REPORT.md)
- [Verification register](../../DDS-240_readme/DDS-240_eko_system/Fluid/FLUIDICS_UNIFICATION_VERIFICATION.csv)

IDE metadata remains ignored by this repository. A snapshot of the current
`.cproject`/`.project` is preserved in the shared Fluidics
`test_artifacts/unification_acceptance_20261008/source_snapshot/` directory.

Ecosystem standard:

```text
/home/andrey/STM32CubeIDE/workspace_1.19.0/DDS-240_readme/DDS-240_eko_system/DDS-240_ECOSYSTEM_STANDARD.md
```

Next session prompt:

```text
/home/andrey/STM32CubeIDE/workspace_1.19.0/DDS-240_readme/DDS-240_eko_system/NEXT_SESSION_PROMPT.md
```

Fluidics status report:

```text
/home/andrey/STM32CubeIDE/workspace_1.19.0/DDS-240_readme/DDS-240_eko_system/Fluid/PUMPS_VALVES_EXECUTOR_REPORT.md
```

Fluidics refactoring plan:

```text
/home/andrey/STM32CubeIDE/workspace_1.19.0/DDS-240_readme/DDS-240_eko_system/Fluid/refactoring_plan.md
```

Fluidics current test baseline:

```text
/home/andrey/STM32CubeIDE/workspace_1.19.0/DDS-240_readme/DDS-240_eko_system/Fluid/FLUIDICS_CURRENT_TEST_BASELINE_20260505.md
```

Pump run duration migration:

```text
/home/andrey/STM32CubeIDE/workspace_1.19.0/DDS-240_readme/DDS-240_eko_system/Fluid/FLUIDICS_PUMP_RUN_DURATION_MIGRATION.md
```
