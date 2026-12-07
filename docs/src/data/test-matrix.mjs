// The facts on the page Test matrix (project/test-matrix.mdx).
//
// jobs: the versions that each job of .github/workflows/ci.yml used, read from the
// CMake summary in the job logs of the CI run on `checked`. The jobs with Spack
// (environment latest) and Homebrew get the newest versions on each run.
// releases: the default package versions of the distribution releases with support
// on `checked`, from the package indexes of the distributions.
// The minimum versions come from the CMake files (scripts/minimums.mjs).

export const checked = '2026-12-07';

// Columns of the job table. `dep` names the minimum in scripts/minimums.mjs.
export const columns = [
  { key: 'compiler', label: 'Compiler' },
  { key: 'boost', label: 'Boost', dep: 'boost' },
  { key: 'cmake', label: 'CMake', dep: 'cmake' },
  { key: 'zeromq', label: 'ZeroMQ', dep: 'zeromq' },
  { key: 'fairlogger', label: 'FairLogger', dep: 'fairlogger' },
  { key: 'fmt', label: 'fmt' },
];

const spackLatest = { boost: '1.92', cmake: '4.5.1', zeromq: '4.3.5', fairlogger: '2.3.1', fmt: '12.2' };
const ubuntu2404 = 'Ubuntu 24.04';

export const groups = [
  {
    title: 'Newest versions',
    source: 'Spack, test/ci/spack-latest.yaml',
    jobs: [
      { name: 'latest-gcc-12', platform: ubuntu2404, compiler: ['GCC', '12.5'], ...spackLatest },
      { name: 'latest-gcc-14', platform: ubuntu2404, compiler: ['GCC', '14.4'], ...spackLatest },
      { name: 'latest-gcc-15', platform: ubuntu2404, compiler: ['GCC', '15.3'], ...spackLatest },
      { name: 'latest-gcc-16', platform: ubuntu2404, compiler: ['GCC', '16.2'], ...spackLatest, note: 'C++20' },
    ],
  },
  {
    title: 'Oldest versions',
    source: 'Spack, test/ci/spack-minimum.yaml',
    jobs: [
      {
        name: 'minimum',
        platform: ubuntu2404,
        compiler: ['GCC', '12.5'],
        boost: '1.74',
        cmake: '3.25.0',
        zeromq: '4.3.4',
        fairlogger: '2.2.0',
        fmt: '11.2',
      },
    ],
  },
  {
    title: 'Packages of the distribution',
    source: 'apt, dnf with EPEL, Homebrew; FairLogger from source',
    jobs: [
      { name: 'almalinux-9-gcc-11', platform: 'AlmaLinux 9', arch: 'container', compiler: ['GCC', '11.5'], boost: '1.75', cmake: '3.31.8', zeromq: '4.3.4', fairlogger: '2.3.2', fmt: '8.1' },
      { name: 'debian-12-gcc-12', platform: 'Debian 12', arch: 'container', compiler: ['GCC', '12.2'], boost: '1.74', cmake: '3.25.1', zeromq: '4.3.4', fairlogger: '2.3.2', fmt: '9.1' },
      { name: 'ubuntu-24.04-arm-gcc-13', platform: ubuntu2404, arch: 'arm64', compiler: ['GCC', '13.3'], boost: '1.83', cmake: '3.31.6', zeromq: '4.3.5', fairlogger: '2.3.2', fmt: '9.1' },
      { name: 'ubuntu-26.04-clang-21', platform: 'Ubuntu 26.04', compiler: ['Clang', '21.1'], boost: '1.90', cmake: '4.5.1', zeromq: '4.3.5', fairlogger: '2.3.2', fmt: '10.1' },
      { name: 'macos-15-apple-clang', platform: 'macOS 15', arch: 'arm64', compiler: ['Apple Clang', '17.0'], boost: '1.92', cmake: '4.5.1', zeromq: '4.3.5', fairlogger: '2.3.2', fmt: '12.2', note: 'does not block a merge' },
    ],
  },
  {
    title: 'Sanitizers',
    source: 'Spack',
    jobs: [
      { name: 'asan+lsan+ubsan', platform: ubuntu2404, compiler: ['GCC', '14.4'], ...spackLatest, note: 'address, leak, undefined behavior' },
      { name: 'tsan', platform: ubuntu2404, compiler: ['GCC', '15.3'], boost: '1.92', cmake: '3.31.12', zeromq: '4.3.5', fairlogger: '2.2.0', fmt: '11.2', note: 'thread; libzmq and libstdc++ instrumented' },
    ],
  },
  {
    title: 'fairmq-tidy',
    source: 'packages of the distribution; LLVM 23 from apt.llvm.org',
    jobs: [
      { name: 'tidy-tool-llvm-18', platform: ubuntu2404, compiler: ['LLVM', '18.1'], what: 'fairmq-tidy, the plugin, fairmq-clangd' },
      { name: 'tidy-tool-llvm-19', platform: ubuntu2404, compiler: ['LLVM', '19.1'], what: 'fairmq-tidy, the plugin, fairmq-clangd' },
      { name: 'tidy-tool-llvm-21', platform: 'Ubuntu 26.04', compiler: ['LLVM', '21.1'], what: 'fairmq-tidy, the plugin, fairmq-clangd' },
      { name: 'tidy-tool-llvm-22', platform: 'Ubuntu 26.04', compiler: ['LLVM', '22.1'], what: 'fairmq-tidy, the plugin' },
      { name: 'tidy-tool-llvm-23', platform: 'Ubuntu 26.04', compiler: ['LLVM', '23.1'], what: 'fairmq-tidy, the plugin' },
    ],
  },
  {
    title: 'Static analysis',
    source: 'Spack, test/ci/spack-latest.yaml',
    jobs: [
      { name: 'static-analysis', platform: ubuntu2404, compiler: ['GCC', '14.4'], what: 'clang-tidy on each file; a warning fails the job' },
    ],
  },
];

// The rows of the version overview. `from` gives the jobs that build FairMQ itself.
export const deps = [
  { label: 'GCC', dep: 'gcc', pick: (j) => j.compiler[0] === 'GCC' && !j.what && j.compiler[1] },
  { label: 'Clang', pick: (j) => j.compiler[0].endsWith('Clang') && `${j.compiler[0] === 'Apple Clang' ? 'Apple ' : ''}${j.compiler[1]}` },
  { label: 'CMake', dep: 'cmake', pick: (j) => j.cmake },
  { label: 'Boost', dep: 'boost', pick: (j) => j.boost },
  { label: 'ZeroMQ', dep: 'zeromq', pick: (j) => j.zeromq },
  { label: 'FairLogger', dep: 'fairlogger', pick: (j) => j.fairlogger },
  { label: 'fmt', pick: (j) => j.fmt },
  { label: 'LLVM', sub: 'fairmq-tidy', dep: 'llvm', pick: (j) => j.compiler[0] === 'LLVM' && j.compiler[1] },
];

// Distribution releases with standard support or free extended support on `checked`.
// `hint` explains a version below the minimum.
export const releases = [
  { name: 'Ubuntu 22.04', until: '2027-05', kind: 'standard', gcc: '11.4', boost: '1.74', cmake: ['3.22.1', '3.25 from pip'], zeromq: '4.3.4', ci: [] },
  { name: 'Ubuntu 24.04', until: '2029-05', kind: 'standard', gcc: '13.3', boost: '1.83', cmake: '3.28.3', zeromq: '4.3.5', ci: ['ubuntu-24.04-arm-gcc-13', 'tidy-tool-llvm-18, 19'] },
  { name: 'Ubuntu 26.04', until: '2031-05', kind: 'standard', gcc: '15.2', boost: '1.90', cmake: '4.2.3', zeromq: '4.3.5', ci: ['ubuntu-26.04-clang-21', 'tidy-tool-llvm-21, 22'] },
  { name: 'Debian 12', until: '2028-06', kind: 'LTS', gcc: '12.2', boost: '1.74', cmake: '3.25.1', zeromq: '4.3.4', ci: ['debian-12-gcc-12'] },
  { name: 'Debian 13', until: '2030-06', kind: 'LTS', gcc: '14.2', boost: '1.83', cmake: '3.31.6', zeromq: '4.3.5', ci: [] },
  { name: 'EL 8', until: '2029-05', kind: 'maintenance', gcc: ['8.5', 'gcc-toolset 11 or later'], boost: ['1.66', 'Boost from Spack'], cmake: '3.26.5', zeromq: '4.3.4', ci: [] },
  { name: 'EL 9', until: '2032-05', kind: 'maintenance', gcc: '11.5', boost: '1.75', cmake: '3.31.8', zeromq: '4.3.4', ci: ['almalinux-9-gcc-11'] },
  { name: 'EL 10', until: '2035-05', kind: 'maintenance', gcc: '14.4', boost: '1.83', cmake: '3.31.8', zeromq: '4.3.5', ci: [] },
  { name: 'macOS 15, Homebrew', until: '2027-09', kind: 'about', gcc: ['Apple Clang 17'], boost: '1.92', cmake: '4.5.1', zeromq: '4.3.5', ci: ['macos-15-apple-clang'] },
];

export const releasesNote =
  'Fedora 44 and 45 ship the newest versions (GCC 16, LLVM 22 and 23). ' +
  'Out of support: Ubuntu 20.04 (2025-05), Debian 11 (LTS until 2026-08), Fedora 43 (2026-12).';
