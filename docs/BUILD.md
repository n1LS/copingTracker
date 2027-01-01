# Build Guide (WIP)

- have a toolchain-rp2040.cmake 

git clone
git submodule --init --recursive
./build.sh

`build.sh` will spit out a bunch of missing declarations and parameters at first run. Set those environment variables and you should be good to go.

## Python tools

`build.py` runs itself inside `.venv` in the repo root, with the packages from `tools/requirements.txt`. It creates the venv on the
first run and installs the packages again whenever that file changes. `--ci` skips the venv (CI installs the requirements
itself), and so does setting `COPING_NO_VENV=1`.

## Targets

- `python3 build.py`: firmware, uploaded with picotool unless `--build-only`.
- `python3 build.py --host`: desktop build with SDL2 (`build-host`).
- `python3 build.py --web`: browser build with Emscripten and SDL2 (`build-web`). Needs `emcc` (`brew install emscripten`).
  Without `--build-only` it serves the result on http://localhost:8000/copingTracker.html.
- `--quick` skips the prebuild and the CMake configure step.

## Web build

- Adapter in `sources/Adapters/Web`. It reuses the Host sources and adds its own main, audio driver and shell page (`shell/`).
- Single threaded (no pthreads, so no COOP/COEP headers needed): the main loop runs from `emscripten_set_main_loop`, audio
  renders inside the SDL audio callback.
- Projects, samples and config live in IndexedDB (IDBFS mounted at `/home/web_user`), synced every few seconds and when the
  page is hidden. The menu (☰, top right corner) imports samples or a zip, exports everything as a zip and saves now.
- The display takes all the room the button pad leaves (the full width in portrait), status messages float over it
  and fade out.
- The page has the nine buttons on screen (pointer events, several can be held at once): below the view in portrait,
  directions left and ALT / NAV / EDIT / ENTER / PLAY right of it in landscape. They set the same button mask as the
  keyboard, through `coping_virtual_button` (HostGUIFactory.cpp) and `EventManager::SetVirtualButtonMask`.
- MIDI goes through Web MIDI (libremidi's emscripten backend). Chrome, Edge and Firefox support it, Safari does not.
- Two tabs open at the same time overwrite each other's stored data.

