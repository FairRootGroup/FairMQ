// Read the minimum versions that the build declares, from the CMake files.
// The page Test matrix marks the tested versions that are at these minimums.
import { readFileSync } from 'node:fs';
import path from 'node:path';

function find(text, re, what, file) {
  const m = text.match(re);
  if (!m) throw new Error(`minimums: no ${what} in ${file}. Update docs/scripts/minimums.mjs.`);
  return m[1];
}

export function minimums(repoRoot) {
  const read = (f) => [f, readFileSync(path.join(repoRoot, f), 'utf8')];
  const [top, topText] = read('CMakeLists.txt');
  const [deps, depsText] = read('cmake/FairMQDependencies.cmake');
  const [settings, settingsText] = read('cmake/FairMQProjectSettings.cmake');
  const pkg = (name) => find(depsText, new RegExp(`find_package2\\(\\w+ ${name} REQUIRED VERSION ([\\d.]+)`), name, deps);
  return {
    cmake: find(topText, /cmake_minimum_required\(VERSION (\d+\.\d+(?:\.\d+)?)/, 'cmake_minimum_required', top),
    gcc: find(settingsText, /FairMQ needs GCC (\d+) or later/, 'GCC check', settings),
    llvm: find(depsText, /fairmq-tidy needs LLVM (\d+) or later/, 'LLVM check', deps),
    boost: pkg('Boost'),
    zeromq: pkg('ZeroMQ'),
    fairlogger: pkg('FairLogger'),
  };
}

// True if the version is at the minimum: equal in each part that the minimum gives.
// For example 11.5 is at the minimum 11, and 3.25.1 is at the minimum 3.25.
export function atMinimum(version, minimum) {
  if (!minimum) return false;
  const v = String(version).split('.');
  return minimum.split('.').every((part, i) => Number(part) === Number(v[i]));
}

// True if the version is older than the minimum.
export function belowMinimum(version, minimum) {
  if (!minimum) return false;
  const v = String(version).split('.').map(Number);
  const m = minimum.split('.').map(Number);
  for (let i = 0; i < m.length; i++) {
    if ((v[i] ?? 0) !== m[i]) return (v[i] ?? 0) < m[i];
  }
  return false;
}
