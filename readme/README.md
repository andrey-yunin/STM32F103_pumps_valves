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

Current board update (2026-10-09): CAN transceiver STB is connected to PB4
(`CAN_STB`). Cube-generated initialization sets it LOW, push-pull, no pull,
low speed before CAN starts. Existing SWD-only configuration frees PB4 from
JTAG. STB stays active during safe-off and service reset; it is not a load
output and is not added to `PumpsValves_AllOff`. Power saving is deferred.
New-board UID: `56FF65065050654812312067`. User-provided F001 and F004 traces
confirm complete replies and matching UID after this change. Full F01–F21
acceptance remains a separate pending block; these observations are partial
evidence, not complete test-program acceptance. See the shared reports below.


Current checkpoint (2026-10-08): executor unification U01-U11 is implemented
for Debug; D04 confirms timer cancellation before STOP/CLOSE DONE and rejects
stale completion events; D03 releases START/OPEN after safety auto-off.
Debug build is clean; bench acceptance of these changes is pending.
Release remains deferred. Shared documentation is outside this Git repository.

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
