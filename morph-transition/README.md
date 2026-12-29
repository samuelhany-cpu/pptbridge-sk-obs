# Morph Scene | OBS 32.2.2 (Windows x64)

Independent, native OBS scene transition. It does **not** modify PPTBridge or
PowerPoint and does not require the Move Transition plugin. Inspired by the
general concept of object-based transitions, including Exeldro's GPL-licensed
[Move Transition](https://github.com/exeldro/obs-move-transition).

## Install
Close OBS. Extract the entire installer ZIP, right-click INSTALL.cmd and choose
Run as administrator (standard OBS under Program Files). For a portable OBS
copy, run INSTALL.cmd with its root directory as the first argument.
The installer changes only morph-scene.dll and keeps a .previous backup.
To uninstall, close OBS, switch your scenes to another transition first,
then remove obs-plugins/64bit/morph-scene.dll from that OBS installation.

## Use
1. In OBS, duplicate a scene or add existing sources to a second scene.
2. Move, resize, rotate or crop the reused source in the second scene.
3. In Scene Transitions click + and choose **Morph Scene**. Set duration to
   600–750 ms for a smooth church livestream transition.
4. Switch between the scenes. The same source moves between its two layouts
   with a smooth start and stop; live video continues playing.
5. New/removed objects fade with a subtle zoom; disable zoom in transition
   properties if desired. Audio crossfades along the selected motion curve.

To morph different sources (e.g. two backgrounds or two different logos),
rename them with a unique common pairing key and distinct suffix:
- Morph:logo|old
- Morph:logo|new

Source identity is matched first. An explicit key must be unique in each scene.
The source content crossfades inside the interpolated rectangle. It is not
optical flow, face warping, or pixel-level image deformation.
Groups/nested scenes are composited as whole objects, not matched recursively.
If two objects change stacking order, the two orders are blended smoothly.

For scene-level filters, special blending modes, crop-to-bounds, HDR,
asymmetric canvas sizes, no shared objects, or excessive capture memory,
Morph Scene safely dissolves the entire scenes instead of approximating them.
Source visibility is honored. V1 uses bilinear texture sampling; per-item
custom scale filters and visibility animations are not reproduced in the
intermediate frame. Exact OBS scene rendering is used at both boundaries.
Audio follows OBS's normal scene-transition mixer. Test cameras, capture
cards, browser sources, and audio in a duplicate collection before live use.

## Build
CMake C++17; the native library uses public libobs headers/API. The Windows CI
uses OBS 32.0.2 compatibility headers and exact OBS 32.2.2 x64 runtime.
The portable matching test has no OBS dependencies:
    cmake -S . -B build-core -DMORPH_CORE_ONLY=ON
    cmake --build build-core
    ctest --test-dir build-core --output-on-failure

License: GPL-2.0-or-later. See LICENSE. No proprietary software or graphics
are bundled. The source package accompanies the compiled installer.
