# Morph Scene 0.2.0 | OBS 32.2.2 (Windows x64)

Independent native OBS scene transition for animated scene layouts. No
PowerPoint, PPTBridge or Move Transition dependency.

## Install
Close OBS. Extract the entire installer ZIP, right-click INSTALL.cmd and choose
Run as administrator (standard OBS under Program Files). For a portable OBS
copy, run INSTALL.cmd with its root directory as the first argument.
The installer changes only morph-scene.dll and keeps a .previous backup.
To uninstall, close OBS, switch your scenes to another transition first,
then remove obs-plugins/64bit/morph-scene.dll from that OBS installation.

## Recreate a PowerPoint-style entrance/exit in OBS
1. Create Scene A with a background, title and image (or camera).
2. Duplicate the scene as Scene B. Keep the same source references. In Scene A
   drag the image completely outside the left edge of the preview, and leave
   its eye icon enabled. Do the same for the title towards the right.
3. In Scene B place the sources at their desired on-screen positions. Change
   size, rotation, or crop as needed.
4. In Scene Transitions choose **Morph Scene**, duration 1500–2000 ms to inspect
   the effect or around 750 ms for a faster livestream. Select the default
   Morph (smooth start and stop) motion curve.
5. Switch between scenes. Each shared source moves, resizes and rotates along
   its actual path while remaining opaque; reversing the switch reverses its
   geometry. Live video stays live. No fade between duplicate snapshots.

For items absent or hidden in one scene, V2 creates a virtual position just
outside the nearest canvas edge (choose a different edge or Fade only in
transition Properties). Full-screen backgrounds do not slide away; separate
lowest full-canvas backgrounds blend with one another. The default works even
if the scenes have no shared source UUIDs.

## Matching sources
- The same OBS source UUID is the strongest match (Add Existing or Duplicate
  Scene). This is the recommended technique for shared cameras and overlays.
- Unambiguous copies such as `Title` and `Title 2` can match by name and OBS
  source type. Disable numbered source matching if you prefer.
- For explicitly paired sources with different content, name them
  `!!logo|old` and `!!logo|new` (the old `Morph:logo|old` syntax also works).
  Each pairing key must be unique in both scenes. Distinct source pixels
  crossfade inside the continuously moving object; a reused source doesn't fade.
- Unfiltered, uncropped groups and identity-transform full-canvas nested scenes
  expand to match individual child objects. Transformed/cropped nested scenes
  and filtered groups remain whole sources. Crop-to-bounds is included.

For two overlapping objects that change stacking order, the two rendering
orders blend smoothly. Audio follows the normal scene-transition mixer.
This is a 2D source morph: OBS sources are flat textures, so the plugin cannot
reconstruct an actual 3D model's unseen sides or perform optical-flow image
deformation. Nonstandard blending, scene-level filters, HDR, asymmetric canvas
sizes and excessive capture memory can still trigger a safe whole-scene
dissolve. The OBS log reports the reason, or counts matched and moving sources.
Per-source filters are rendered normally; intermediate per-item custom scale
filters and item visibility transitions are not reproduced. OBS renders the
exact original scenes at the boundaries.

## Build and validation
C++17 with libobs's public API. Windows CI uses OBS 32.0.2 compatibility headers
and the exact OBS 32.2.2 x64 runtime. GPU smoke tests assert actual rendered
pixels for off-screen entrance and exit, reverse motion, opaque unpaired
objects, no common UUIDs, grouped sources, crop-to-bounds, duplicate matching,
2D rotation, resize and paired distinct-source blending.
Test a duplicate of your actual scene collection before a live event.

Portable tests:
    cmake -S . -B build-core -DMORPH_CORE_ONLY=ON
    cmake --build build-core
    ctest --test-dir build-core --output-on-failure

License: GPL-2.0-or-later. See LICENSE. No proprietary software or graphics
are bundled. The source package accompanies the compiled installer.
