# MAM architecture

Start with the [execution contract](ENGINE-CONTRACT.md) for the engine and
the [console architecture](CONSOLE-ARCHITECTURE.md) for SwiftUI, the C ABI
and the native session controller. The [audio core overview](MAMAudioCore.md)
records both the original design and implementation limits.

| What you are changing | Canonical documents |
| --- | --- |
| C++ libraries, linking and object ownership | [C++ boundaries](CPP-BOUNDARIES.md) |
| Device callbacks, scheduling and worker lifetimes | [Prepared realtime processing](PREPARED-REALTIME.md), [offline scheduler](OFFLINETOPOSCHEDULER.md), [worker lifecycle](OFFLINE-WORKERS.md) |
| Frames, clocks, looping and reproducibility | [Timing](TIMING.md), [offline session rendering](OFFLINE-SESSIONS.md), [randomness](RANDOMNESS.md) |
| Session topology and DSP | [Sessions](SESSION.md), [buses](SessionBuses.md), [sidechains](Sidechain.md), [modulation](LFO.md), [native stem assembly](../NATIVE-STEMS.md) |
| Musical controls and user interface | [Console interaction design](DESIGN.md), [controller map format](../CONTROLLER-MAPS.md) |
| Decisions and verification | [Decision records](../decisions/README.md), [verification history](../verification/README.md) |

Use the [plans index](../plans/README.md) for implementation priorities and the
[documentation index](../README.md) for operating and building MAM.
