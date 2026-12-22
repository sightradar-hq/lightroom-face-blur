# Test report (v1.1.0, December 2026)

## What was tested, and where

| Area | Where |
| --- | --- |
| Detector program (`tests/detector/test_cli.py`): finding and hiding faces, metadata, hidden previews, colour, PNG, all 8 photo orientations, names, size limit, damaged files, full disk, no network calls | Linux and macOS |
| Plug-in logic (`tests/lua/test_core.lua`) | Lua 5.1, the version Lightroom uses |
| The export code with a stand-in for the Lightroom SDK and the real detector (`tests/lua/test_filter.lua`): every way the detector can fail, cancel, several exports, difficult file names, overwriting, preview | Linux and macOS |
| The command line through `cmd.exe` (`tests/lua/test_windows.lua`) | Windows |
| Synthetic crowd photo (`tests/detector/eval_crowd.py`) | macOS, Windows, Linux |
| **A real Lightroom Classic** | **Not yet.** See [MANUAL_TEST_CHECKLIST.md](MANUAL_TEST_CHECKLIST.md) |

The rule behind the export tests: whatever goes wrong, no file in the export
folder may show an uncovered face, unless the user switched that protection off,
and then a warning is always shown.

What the stand-in cannot show: the real look of the dialog, whether names from the
People view arrive in the right place on cropped or turned photos, the macOS
question about the downloaded program, and antivirus programs on Windows.

## What to expect

No detector finds every face. It finds every face of the synthetic crowd photo in
this repo. On real event and group photos it misses some, mostly small ones. High
sensitivity finds more, but may also blur a hand or some cloth.

No cover is a promise that nobody can recognise a person: hair, clothes and the
place can still give someone away. For a sensitive photo, use the black box or
Pixelate. Check every photo before you publish it.
