/* SPDX-License-Identifier: GPL-3.0-only */

#ifndef CORE_PROFILER_H
#define CORE_PROFILER_H

/* Applies persisted telemetry & Developer Options settings, binding hooks only
 * when profiling or debug overlays are active (zero overhead when all Off). */
void core_profiler_init(void);

/* Registers Performance (Storage Mode, Power Profile) and Developer Options
 * (Telemetry Profiler, Flush, Status, FPS Bar, Memory Bar, PowerMgmt Log) screens. */
void core_profiler_register(void);

/* Writes current telemetry snapshot to /Revision/Logs/perf.txt. Returns 1 on success. */
int core_profiler_flush(void);

#endif
