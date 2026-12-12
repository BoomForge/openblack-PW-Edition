# Black & White — PW Remastered
Native Linux OpenBlack fork (GPL-3.0). Original game data is required and is not included.
Run `bash play.sh "/path/to/installed/Black & White"` in the unpacked Linux runtime. Subsequent launches use the remembered path.
Edit `texture-overrides/meshes/0045.png` for mesh texture hexadecimal ID 0045; preserve the source aspect ratio, dimensions up to 2048. Landscape layer files: `texture-overrides/terrain/<original LND basename without extension>/<four-digit hexadecimal material index>.png` (256, 512 or 1024 square).
Restart to load overrides. Delete or rename the PNG to revert. Original archives are read-only; invalid replacements and failed GPU uploads fall back. Check logs/latest.log for PW messages.
The terrain array uses a shared layer resolution and a 192 MiB upload limit. Creature embedded textures, bump maps, mipmaps, live reload and grass are not yet implemented.
Acceptance: start Land1 using legally obtained game data; verify baseline rendering, replace one recognizable mesh and terrain layer, restart and compare; remove both and verify restoration. No claim of full original campaign parity.
