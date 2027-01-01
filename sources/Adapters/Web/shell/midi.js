/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2026 nILS Podewski
 *
 * This file is part of the copingTracker firmware
 *
 * Emscripten --pre-js: the Web MIDI access object as the emscripten backend of libremidi needs it. The backend stores
 * the object in globalThis.__libreMidi_access, this intercepts that:
 *  - before the access is granted (or without Web MIDI) there are no ports, the backend would throw on undefined
 *  - a port it asks for by an unknown id is a dummy, its close code passes no id and would throw
 *  - the tracker is told when the ports appear or change
 */

(function () {
  var access = { inputs: new Map(), outputs: new Map() };

  function portsChanged() {
    // not from within the caller. The access is only asked for by C++ code, so the runtime is up.
    setTimeout(function () {
      if (Module._coping_midi_ports_changed) Module._coping_midi_ports_changed();
    }, 0);
  }

  function lookup(map) {
    return {
      get: function (id) { return map.get(id) || {}; },
      values: function () { return map.values(); }
    };
  }

  Object.defineProperty(globalThis, '__libreMidi_access', {
    configurable: true,
    get: function () { return access; },
    set: function (granted) {
      access = { inputs: lookup(granted.inputs), outputs: lookup(granted.outputs) };
      granted.onstatechange = portsChanged;
      portsChanged();
    }
  });
})();
