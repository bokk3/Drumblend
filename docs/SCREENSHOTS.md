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
