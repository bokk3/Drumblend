# Screenshots

Every view of the editor, rendered by the test suite from the demo library (a kick and a snare, three mics, three layers). Regenerate them after GUI changes with:

```
set DRUMBLEND_SCREENSHOTS=docs\screenshots
build\DrumBlendTests_artefacts\Release\DrumBlendTests.exe "[.screenshots]"
```

They are made with the software renderer; hosts draw through Direct2D (Windows) or Core Graphics (macOS), so fonts and anti-aliasing differ slightly. The kit is the one built in `tests/GuiTests.cpp`: pad 1 kick, pads 2 and 5 snare (pad 5 routed to Aux 4, which is not enabled, hence the warning triangle in the Mixer), and the snare's loudest layer with its own blend.

## Kit view

![Kit view](screenshots/kit.png)

The same pad with the loudest layer selected for editing (its own blend in the Mic Blend panel):

![Kit view, layer selected](screenshots/kit-layer.png)

At the minimum window size (1000 × 640):

![Kit view at the minimum size](screenshots/kit-min.png)

## Mixer view

![Mixer view](screenshots/mixer.png)

At the minimum window size:

![Mixer view at the minimum size](screenshots/mixer-min.png)

## Align view

![Align view](screenshots/align.png)

## Browser

![Browser](screenshots/browser.png)

## Settings

![Settings](screenshots/settings.png)

## Import Wizard

Built from a demo source folder (two sounds, three mics, three layers, three takes).

| Step | |
|---|---|
| Source | ![Source](screenshots/wizard-1-source.png) |
| Map | ![Map](screenshots/wizard-2-map.png) |
| Mics | ![Mics](screenshots/wizard-3-mics.png) |
| Layers | ![Layers](screenshots/wizard-4-layers.png) |
| Validate | ![Validate](screenshots/wizard-5-validate.png) |
| Analyse | ![Analyse](screenshots/wizard-6-analyse.png) |
| Review | ![Review](screenshots/wizard-7-review.png) |
| Write | ![Write](screenshots/wizard-8-write.png) |

The Review picture is taken before the selected sound has loaded, so its waveform area is empty; in the plug-in the mics appear overlaid there.

