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

Current checkpoint (2026-10-12): agreed U01–U11 Debug and D03/D04 code
reviewed against HC/Thermo; no additional firmware correction required.
Watchdog test hooks (CAN yield, Dispatcher yield, CAN busy-loop, boot CSR)
are retained behind APP_WATCHDOG_TEST_HOOKS=0. All injection flags are off.

F17–F19 passed within rev2 scope and documented instrumentation limits.
F20 passed 10 two-channel CAN cycles and 121-second idle. F21 passed a full
Debug build (0 errors/warnings), user-confirmed flashing, F001/F004/F007,
and channel 0 RUN, START auto-off, restart and STOP with physical confirmation.
F20/F21 remain PARTIAL because valve coverage is missing. Channels 2–15,
exact electrical OFF timing and independent final Flash hash readback are
not verified. Release remains deferred. Earlier partial results stay partial;
this is completion of the current stand scope, not full board acceptance.

Final ELF SHA256:
`5070c513b3dce32d94993303805121e2d151bfb6a00951219de66e0974382e3f`.
Node 0x30, UID `56FF65065050654812312067`. Last F007: RX=8, TX=38,
error metrics 0003–0012 zero. Final debugger sessions closed with original
DBGMCU_CR=0 restored and read back; prior 09 October silence remains unexplained.
PB4 CAN_STB remains LOW and outside load AllOff; SWD is retained.

Shared reports remain outside Git. Their final hashes and evidence hashes
are recorded in [session manifest](session_20261012.json). The prior
[09 October manifest](session_20261009.json) is historical.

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
