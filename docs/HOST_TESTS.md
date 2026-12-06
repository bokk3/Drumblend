# Host tests

Manual host test log (SPEC §17.3). One row per run. Result: ✅ pass · ⚠️ pass with notes · ❌ fail.

| Date | Build | Host + version | OS / CPU | Format | Checklist items | Result | Notes |
|---|---|---|---|---|---|---|---|
| | | | | | | | |

## M0 smoke test (skeleton)

1. Host scans the plug-in without errors (FL: *Options → Manage plugins → Find plugins*; Logic: *Plug-in Manager*, AU passes validation).
2. Insert DrumBlend on an instrument track / FL channel. The editor opens (dark window with "DrumBlend" and the version).
3. Resize the editor; close and reopen it: the size is remembered.
4. Save the project, reopen it: the plug-in loads, the size is still remembered.
5. Automation list shows the parameter groups *Pad 1 … Pad 16*, *Mics*, *Master* (313 parameters).
6. Logic: the track's instrument slot offers *DrumBlend → Stereo* and *Multi Output (16x Stereo)*.
7. FL: the wrapper's *Processing* tab lists outputs *Main* and *Aux 2 … Aux 16*.
