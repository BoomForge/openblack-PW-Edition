# Black & White — PW Remastered
Native Linux OpenBlack fork (GPL-3.0). Original game data is required and is not included.
Run `bash play.sh "/path/to/installed/Black & White"` in the unpacked Linux runtime. Subsequent launches use the remembered path.
Edit `texture-overrides/meshes/0045.png` for mesh texture hexadecimal ID 0045; preserve the source aspect ratio, dimensions up to 2048. Landscape layer files: `texture-overrides/terrain/<original LND basename without extension>/<four-digit hexadecimal material index>.png` (256, 512 or 1024 square).
Restart to load overrides. Delete or rename the PNG to revert. Original archives are read-only; invalid replacements and failed GPU uploads fall back. Check logs/latest.log for PW messages.
The terrain array uses a shared layer resolution and a 192 MiB upload limit. Creature embedded textures, bump maps, mipmaps, live reload and grass are not yet implemented.
Acceptance: start Land1 using legally obtained game data; verify baseline rendering, replace one recognizable mesh and terrain layer, restart and compare; remove both and verify restoration. No claim of full original campaign parity.

## PW camera controls and desktop installation
W/A/S/D or arrows move on the ground plane, Q pitches up, E pitches down, middle-mouse drag turns the camera in place, wheel zooms. Hold Ctrl with W/S (or Up/Down) to pitch up/down instead of moving. Hold either Shift to double ground-plane movement speed; pitch, rotation and zoom sensitivity are unchanged. Ctrl+A/D still strafes. F10 shows villager details; Ctrl+K is quick-save and Ctrl+L remains quick-load in PW mode. Set PW_CAMERA_CONTROLS=0 before launching for the legacy camera. The existing debug menus are the development workbench, not a separate full-featured editor.
Run `bash install-desktop.sh` after setting the game path through play.sh, or pass the unpacked runtime directory and original game directory explicitly. This installs a user-local application named Black & White - PW Editor and keeps existing texture overrides on upgrades. Relaunch from the applications menu. No root privileges required.
