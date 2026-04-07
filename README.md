# GoalReplayTrigger

`GoalReplayTrigger` is a small BakkesMod plugin that sends a Windows hotkey when Rocket League goals happen. It is meant for Streamlabs Desktop replay hotkeys, so Streamlabs keeps handling the replay buffer and this plugin only decides when to press the hotkey.

## What it does

- Hooks Rocket League's real goal event through BakkesMod.
- Ignores replay playback so one goal does not trigger twice.
- Defaults to only triggering when you score.
- Sends a configurable hotkey like `CTRL+SHIFT+R`.
- Includes `grt_test` so you can verify the hotkey before loading into a match.

## Files

- `GoalReplayTrigger.cpp`: plugin source
- `build_plugin.cmd`: builds the DLL and copies it into BakkesMod's plugins folder when possible

## Prerequisites

- BakkesMod installed
- Streamlabs Desktop installed
- Visual Studio with Desktop development with C++

The build script checks a few common SDK locations first:

- `%APPDATA%\bakkesmod\bakkesmod\bakkesmodsdk`
- `bakkesmod\bakkesmodsdk` inside this project
- `external\BakkesModSDK` inside this project

If your SDK lives somewhere else, pass that path to the build script directly.

## Streamlabs setup

1. In Streamlabs Desktop, enable Replay Buffer / Instant Replay.
2. Set a hotkey for saving or playing your replay.
3. Use the same hotkey in this plugin.

If the hotkey test works in Windows but not while Rocket League is open, run Streamlabs Desktop and Rocket League with the same privilege level.

## Build

Open a normal Command Prompt or PowerShell in this folder and run:

```bat
build_plugin.cmd
```

If your BakkesMod SDK lives somewhere else:

```bat
build_plugin.cmd "C:\path\to\bakkesmodsdk"
```

On success, the script builds `build\GoalReplayTrigger.dll` and tries to copy it to:

```text
%APPDATA%\bakkesmod\bakkesmod\plugins
```

## Build without Visual Studio

This machine does not currently appear to have the Microsoft C++ build tools installed, so the repo also includes a GitHub Actions workflow at `.github/workflows/build.yml`.

If you push this repo to GitHub, the workflow will:

1. Check out your code
2. Check out `bakkesmodorg/BakkesModSDK` into `bakkesmod\bakkesmodsdk`
3. Run `build_plugin.cmd`
4. Upload `GoalReplayTrigger.dll` as a workflow artifact

The workflow is set to run on pushes to any branch, so pushing `codex/goal-replay-trigger` is enough to get your first build.

## Load the plugin

Use the BakkesMod console in Rocket League:

```text
plugin load GoalReplayTrigger
```

To load it automatically each time, add this line to `%APPDATA%\bakkesmod\bakkesmod\cfg\plugins.cfg`:

```text
plugin load GoalReplayTrigger
```

## Configure it

Set these in the BakkesMod console:

```text
grt_hotkey CTRL+SHIFT+R
grt_enabled 1
grt_local_only 1
grt_delay_ms 350
grt_cooldown_ms 12000
grt_debug 1
writeconfig
```

## Useful commands

- `grt_test`: sends the configured hotkey immediately
- `grt_status`: prints the current plugin state and settings
- `grt_refresh`: refreshes the saved local goal baseline

## Behavior notes

- `grt_local_only 1` means only your goals trigger the hotkey.
- `grt_local_only 0` means any goal in the match triggers it.
- `grt_delay_ms` gives Rocket League a moment to update the local goal count before the plugin checks who scored.
- `grt_cooldown_ms` prevents accidental double triggers.

## Troubleshooting

- If `grt_test` does not trigger Streamlabs, the problem is the hotkey path, not the goal detection.
- If the plugin loads but never triggers on your goals, leave `grt_debug 1` on and check the BakkesMod console with `F6`.
- If the build script says the SDK is missing, confirm BakkesMod is installed or pass the SDK path to `build_plugin.cmd`.
