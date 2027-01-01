/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2026 nILS Podewski
 *
 * This file is part of the copingTracker firmware
 *
 * Emscripten --pre-js: persists the home directory in IndexedDB (IDBFS) and offers import / export helpers to the
 * shell. Needs -lidbfs.js -sFORCE_FILESYSTEM=1, the zip helpers need the global JSZip.
 */

(function () {
  // HOME of an Emscripten program, HostFileSystem is rooted here
  var HOME = '/home/web_user';
  // SD_BASE_DIR and friends of Application/Persistency/PersistenceConstants.h
  var BASE = HOME + '/copingTracker';
  var SAMPLES = BASE + '/samples';
  var BASE_SUBDIRS = ['projects', 'samples', 'instruments', 'renders', 'themes'];
  // MAX_INSTRUMENT_FILENAME_LENGTH, includes ".wav", longer library samples are not loadable
  var MAX_SAMPLE_NAME = 24;
  var SYNC_INTERVAL_MS = 3000;

  // stays false when loading failed: writing the (empty) memory FS back would delete what is stored
  var loaded = false;
  var inFlight = null;
  var queued = null;

  function deferred() {
    var d = {};
    d.promise = new Promise(function (resolve, reject) {
      d.resolve = resolve;
      d.reject = reject;
    });
    return d;
  }

  function startSync(d) {
    inFlight = d;
    var done = function (err) {
      inFlight = null;
      if (err) {
        console.error('copingTracker: saving to IndexedDB failed', err);
        d.reject(err);
      } else {
        d.resolve();
      }
      if (queued) {
        var next = queued;
        queued = null;
        startSync(next);
      }
    };
    try {
      FS.syncfs(false, done);
    } catch (e) {
      done(e);
    }
  }

  // Resolves once a sync that started after this call has finished.
  function sync() {
    if (!loaded) {
      return Promise.reject(new Error('Persistent storage is not available'));
    }
    if (inFlight) {
      if (!queued) queued = deferred();
      return queued.promise;
    }
    var d = deferred();
    startSync(d);
    return d.promise;
  }

  function syncQuietly() {
    if (loaded) sync().catch(function () {});
  }

  function mountHome() {
    var finished = false;
    var finish = function (err) {
      if (finished) return;
      finished = true;
      if (err) {
        console.error('copingTracker: loading from IndexedDB failed, nothing will be saved', err);
        Module.copingPersistenceError = String((err && err.message) || err);
      } else {
        loaded = true;
        setInterval(syncQuietly, SYNC_INTERVAL_MS);
        document.addEventListener('visibilitychange', function () {
          if (document.visibilityState === 'hidden') syncQuietly();
        });
        window.addEventListener('pagehide', syncQuietly);
        // ask the browser not to evict the data under storage pressure
        if (navigator.storage && navigator.storage.persist) {
          navigator.storage.persist().catch(function () {});
        }
      }
      removeRunDependency('idbfs-load');
    };

    addRunDependency('idbfs-load');
    try {
      FS.mkdirTree(HOME);
      FS.mount(IDBFS, {}, HOME);
      FS.syncfs(true, finish);
    } catch (e) {
      finish(e);
    }
  }

  function pathExists(path) {
    return FS.analyzePath(path).exists;
  }

  // Splits a relative path into its parts, null when it would leave the target directory.
  function safeParts(path) {
    var parts = path.replace(/\\/g, '/').split('/').filter(function (p) {
      return p !== '' && p !== '.';
    });
    return parts.length && parts.indexOf('..') < 0 ? parts : null;
  }

  function writeFile(path, data) {
    FS.mkdirTree(path.substring(0, path.lastIndexOf('/')) || '/');
    FS.writeFile(path, data);
  }

  // A library sample name the tracker can load: plain ASCII, ".wav", at most MAX_SAMPLE_NAME characters and not
  // the same as another file of this import.
  function sampleName(name, taken) {
    var stem = name.replace(/\.wav$/i, '').normalize('NFKD').replace(/[\u0300-\u036f]/g, '')
      .replace(/[^\x20-\x7e]|[\\/:*?"<>|]/g, '_').replace(/^\.+/, '') || 'sample';
    var candidate = stem.slice(0, MAX_SAMPLE_NAME - 4) + '.wav';
    for (var i = 2; taken.has(candidate.toLowerCase()); i++) {
      var suffix = '~' + i + '.wav';
      candidate = stem.slice(0, MAX_SAMPLE_NAME - suffix.length) + suffix;
    }
    taken.add(candidate.toLowerCase());
    return candidate;
  }

  async function extractZip(file, result) {
    if (typeof JSZip === 'undefined') throw new Error('JSZip is not loaded, cannot read zip files');
    var zip = await JSZip.loadAsync(await file.arrayBuffer());
    var entries = Object.keys(zip.files);
    for (var i = 0; i < entries.length; i++) {
      var entry = zip.files[entries[i]];
      var parts = safeParts(entry.name);
      if (!parts || parts[0] === '__MACOSX' || parts[parts.length - 1] === '.DS_Store') continue;
      // a zip of the contents of the copingTracker folder instead of the folder itself
      if (BASE_SUBDIRS.indexOf(parts[0]) >= 0) parts.unshift('copingTracker');
      var path = HOME + '/' + parts.join('/');
      if (entry.dir) {
        FS.mkdirTree(path);
      } else {
        writeFile(path, await entry.async('uint8array'));
        result.written.push(path);
      }
    }
  }

  // Zip files are extracted into HOME, all others are written into targetDir.
  // Resolves to {written: [path], renamed: [{from, to}], skipped: [name]}.
  async function importFiles(fileList, targetDir) {
    var files = Array.from(fileList || []);
    var dir = (targetDir || SAMPLES).replace(/\/+$/, '');
    var result = { written: [], renamed: [], skipped: [] };
    var taken = new Set();

    for (var i = 0; i < files.length; i++) {
      var file = files[i];
      if (/\.zip$/i.test(file.name)) {
        await extractZip(file, result);
        continue;
      }
      var name = file.name;
      if (dir === SAMPLES) {
        if (!/\.wav$/i.test(name)) {
          result.skipped.push(name);
          continue;
        }
        name = sampleName(name, taken);
        if (name !== file.name) result.renamed.push({ from: file.name, to: name });
      } else if (!safeParts(name)) {
        result.skipped.push(name);
        continue;
      }
      var path = dir + '/' + name;
      writeFile(path, new Uint8Array(await file.arrayBuffer()));
      result.written.push(path);
    }

    if (loaded) await sync();
    return result;
  }

  // [{name, path, isDir, size}] of a directory, empty when it does not exist.
  function listDir(path) {
    var dir = (path || HOME).replace(/\/+$/, '');
    if (!pathExists(dir)) return [];
    return FS.readdir(dir)
      .filter(function (name) {
        return name !== '.' && name !== '..';
      })
      .sort()
      .map(function (name) {
        var stat = FS.stat(dir + '/' + name);
        var isDir = FS.isDir(stat.mode);
        return { name: name, path: dir + '/' + name, isDir: isDir, size: isDir ? 0 : stat.size };
      });
  }

  function addToZip(zip, dir) {
    listDir(dir).forEach(function (entry) {
      if (entry.isDir) {
        addToZip(zip.folder(entry.name), entry.path);
      } else {
        zip.file(entry.name, FS.readFile(entry.path), { date: FS.stat(entry.path).mtime });
      }
    });
  }

  // Downloads a directory tree as zip, the paths inside are relative to dir.
  async function exportZip(dir) {
    if (typeof JSZip === 'undefined') throw new Error('JSZip is not loaded, cannot create zip files');
    var root = (dir || HOME).replace(/\/+$/, '');
    var zip = new JSZip();
    addToZip(zip, root);
    var blob = await zip.generateAsync({ type: 'blob', compression: 'DEFLATE' });

    var stamp = new Date().toISOString().slice(0, 19).replace(/[-:]/g, '').replace('T', '-');
    var base = root === HOME ? 'copingTracker' : root.substring(root.lastIndexOf('/') + 1);
    var link = document.createElement('a');
    link.href = URL.createObjectURL(blob);
    link.download = base + '-' + stamp + '.zip';
    document.body.appendChild(link);
    link.click();
    link.remove();
    setTimeout(function () {
      URL.revokeObjectURL(link.href);
    }, 10000);
  }

  Module.copingSync = sync;
  Module.copingImportFiles = importFiles;
  Module.copingExportZip = exportZip;
  Module.copingListDir = listDir;

  if (!Module.preRun) Module.preRun = [];
  if (typeof Module.preRun === 'function') Module.preRun = [Module.preRun];
  Module.preRun.push(mountHome);
})();
