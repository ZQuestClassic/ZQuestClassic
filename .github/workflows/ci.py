import argparse
import hashlib
import json
import logging
import os
import platform
import re
import shlex
import shutil
import subprocess
import sys
import tarfile
import time
import zipfile

from dataclasses import dataclass
from pathlib import Path
from typing import Any, Callable, Optional

import discord
import requests

script_dir = Path(__file__).parent.absolute()
root_dir = script_dir.parent.parent
tmp_dir = root_dir / ".tmp"


logging.basicConfig(
    level=logging.INFO,
    format='%(asctime)s [%(levelname)s] %(message)s',
    datefmt='%Y-%m-%d %H:%M:%S',
)
logger = logging.getLogger(__name__)


def command(name: str, help: Optional[str] = None):
    """Decorator to register a function as a CLI command."""

    def decorator(func: Callable):
        func._cli_command = name
        func._cli_help = help
        return func

    return decorator


def argument(*name_or_flags, **kwargs):
    """Decorator to register an argument for a CLI command."""

    def decorator(func: Callable):
        if not hasattr(func, "_cli_args"):
            func._cli_args = []
        # Store in reverse order because decorators are applied bottom-to-top
        func._cli_args.insert(0, (name_or_flags, kwargs))
        return func

    return decorator


@dataclass
class CiContext:
    """Shared state and platform-specific configuration for CI operations."""

    arch: str
    compiler: str
    config: str
    release_version: str
    repo: str
    build_folder_base: Path

    system: str = platform.system()

    @property
    def is_windows(self) -> bool:
        return self.system == 'Windows'

    @property
    def is_mac(self) -> bool:
        return self.system == 'Darwin'

    @property
    def is_linux(self) -> bool:
        return self.system == 'Linux'

    @property
    def platform_label(self) -> str:
        if self.is_windows:
            return f'windows-{self.arch_label}'
        if self.is_mac:
            # Arch-neutral on purpose: this becomes the compile-time
            # RELEASE_PLATFORM string, which both slices of a universal
            # binary share.
            return 'mac-universal' if self.arch == 'universal' else 'mac'
        if self.is_linux:
            return f'linux-{self.arch}'
        return self.system.lower()

    @property
    def arch_label(self) -> str:
        if self.is_windows:
            return {'win32': 'x86', 'arm64': 'arm64'}.get(self.arch, 'x64')
        return self.arch

    @property
    def vcpkg_triplet(self) -> str:
        return f'{self.arch_label}-windows'

    def get_binary_dir(self) -> Path:
        """Determines the correct binary folder path based on OS extraction logic."""
        if self.is_windows:
            return self.build_folder_base
        elif self.is_mac:
            binary_dir = (
                self.build_folder_base / "ZQuest Classic.app" / "Contents" / "Resources"
            )
        elif self.is_linux:
            binary_dir = self.build_folder_base / "bin"

        if binary_dir.exists():
            return binary_dir

        return self.build_folder_base


def run_cmd(cmd, env=None, cwd=None, shell=False, retry_delays=()):
    """Helper to run a subprocess command with logging and error handling.

    A non-zero exit is retried once per entry in `retry_delays`, sleeping that
    many seconds first, before the script exits with the command's code.
    """
    if isinstance(cmd, str) and not shell:
        cmd_str = cmd
        # posix=False helps preserve Windows paths if they contain backslashes
        is_posix = platform.system() != 'Windows'
        cmd = shlex.split(cmd, posix=is_posix)
    elif isinstance(cmd, list):
        cmd = [str(c) for c in cmd]
        cmd_str = shlex.join(cmd)
    else:
        cmd_str = str(cmd)

    logger.info(f"Running: {cmd_str}")
    retries = len(retry_delays)
    for attempt in range(retries + 1):
        try:
            subprocess.run(cmd, env=env, cwd=cwd, shell=shell, check=True)
            return
        except subprocess.CalledProcessError as e:
            if attempt < retries:
                delay = retry_delays[attempt]
                logger.warning(
                    f"Command failed with exit code {e.returncode}, retrying in "
                    f"{delay}s ({attempt + 1}/{retries}): {cmd_str}"
                )
                time.sleep(delay)
                continue
            logger.error(f"Command failed with exit code {e.returncode}: {cmd_str}")
            sys.exit(e.returncode)
        except OSError as e:
            logger.error(f"Failed to execute command: {e}")
            sys.exit(1)


def run_python_cmd(cmd, env=None, cwd=None, shell=False):
    """Helper to run a python command with -Xutf8."""
    prefix = [sys.executable, "-Xutf8"]
    if shell:
        prefix_str = " ".join(shlex.quote(p) for p in prefix)
        if isinstance(cmd, list):
            cmd = f"{prefix_str} {shlex.join([str(c) for c in cmd])}"
        else:
            cmd = f"{prefix_str} {cmd}"
    else:
        if isinstance(cmd, str):
            is_posix = platform.system() != 'Windows'
            cmd = shlex.split(cmd, posix=is_posix)
        cmd = prefix + [str(c) for c in cmd]

    return run_cmd(cmd, env=env, cwd=cwd, shell=shell)


# -----------------------------------------------------------------------------
# build.yml
# -----------------------------------------------------------------------------


def configure_signatures(ctx: CiContext):
    """Generates the metadata.h C++ header file based on the target compiler."""
    logger.info(
        f"Configuring signatures for compiler: {ctx.compiler}, version: {ctx.release_version}"
    )

    metadata_dir = root_dir / "src/metadata"
    metadata_dir.mkdir(parents=True, exist_ok=True)
    metadata_file = metadata_dir / "metadata.h"

    lines = ['#define __TIMEZONE__ "UTC"', '']

    if ctx.compiler == 'msvc':
        lines.extend(
            [
                '#define COMPILER_V_FIRST (_MSC_VER/100)',
                '#define COMPILER_V_SECOND (_MSC_VER%100)',
                '#define COMPILER_V_THIRD (_MSC_FULL_VER%100000)',
                '#define COMPILER_V_FOURTH _MSC_BUILD',
                '#define COMPILER_NAME "MSVC"',
                '#define METADATA_IMPL_STRINGIFY(x) #x',
                '#define COMPILER_VERSION METADATA_IMPL_STRINGIFY(_MSC_FULL_VER)',
                '',
            ]
        )

        # Parse version for MSVC (.rc files)
        version_match = re.match(r"(\d+)\.(\d+)\.(\d+)", ctx.release_version)
        if version_match:
            lines.append(f'#define V_ZC_FIRST {version_match.group(1)}')
            lines.append(f'#define V_ZC_SECOND {version_match.group(2)}')
            lines.append(f'#define V_ZC_THIRD {version_match.group(3)}')
        else:
            logger.warning(
                f"Could not parse major.minor.patch from '{ctx.release_version}'"
            )
            lines.extend(
                [
                    '#define V_ZC_FIRST 0',
                    '#define V_ZC_SECOND 0',
                    '#define V_ZC_THIRD 0',
                ]
            )

        prerelease_match = re.match(r".*prerelease\.(\d+)", ctx.release_version)
        if prerelease_match:
            lines.append(f'#define V_ZC_FOURTH {prerelease_match.group(1)}')
        else:
            lines.append('#define V_ZC_FOURTH 0')

    elif ctx.compiler == 'clang':
        lines.extend(
            [
                '#define COMPILER_V_FIRST __clang_major__',
                '#define COMPILER_V_SECOND __clang_minor__',
                '#define COMPILER_V_THIRD __clang_patchlevel__',
                '#define COMPILER_V_FOURTH 0',
                '#define COMPILER_NAME "clang"',
                '#define COMPILER_VERSION __clang_version__',
            ]
        )

    elif ctx.compiler == 'gcc':
        lines.extend(
            [
                '#define COMPILER_V_FIRST __GNUC__',
                '#define COMPILER_V_SECOND __GNUC_MINOR__',
                '#define COMPILER_V_THIRD __GNUC_PATCHLEVEL__',
                '#define COMPILER_V_FOURTH 0',
                '#define COMPILER_NAME "gcc"',
                '#define COMPILER_VERSION __VERSION__',
            ]
        )

    else:
        logger.error(f"Unknown compiler: {ctx.compiler}")
        sys.exit(1)

    lines.append('')

    metadata_file.write_text('\n'.join(lines) + '\n')

    logger.info(f"Successfully generated {metadata_file}")


BISON_VERSION = "3.8.2"
BISON_SHA256 = "9bba0214ccf7f1079c5d59210045227bcf619519840ebfa80cd3849cff5a5bf2"
# ftp.gnu.org and the ftpmirror.gnu.org redirector are the same FSF host, so
# when it is down neither helps. Try independent mirrors first; the checksum
# makes any of them as trustworthy as the origin.
GNU_MIRRORS = [
    "https://mirrors.kernel.org/gnu",
    "https://mirrors.ocf.berkeley.edu/gnu",
    "https://mirror.csclub.uwaterloo.ca/gnu",
    "https://mirrors.dotsrc.org/gnu",
    "https://ftpmirror.gnu.org/gnu",
    "https://ftp.gnu.org/gnu",
]


def download_bison() -> Path:
    filename = f"bison-{BISON_VERSION}.tar.xz"
    tarball = Path(filename).absolute()
    for mirror in GNU_MIRRORS:
        url = f"{mirror}/bison/{filename}"
        logger.info(f"Downloading {url}")
        result = subprocess.run(
            ['curl', '-sSfL', '--connect-timeout', '20', '--max-time', '300']
            + ['-o', str(tarball), url]
        )
        if result.returncode != 0:
            logger.warning(f"Download failed (curl exit {result.returncode})")
            continue

        digest = hashlib.sha256(tarball.read_bytes()).hexdigest()
        if digest != BISON_SHA256:
            logger.warning(f"sha256 mismatch: {digest}")
            continue

        return tarball

    logger.error("Could not download bison from any mirror")
    sys.exit(1)


@command("install-deps", help="Install OS-level dependencies")
def install_deps(ctx: CiContext, args):
    logger.info("Starting dependency installation...")

    if ctx.is_mac:
        logger.info("macOS detected. Installing via Homebrew.")
        run_cmd("brew install ninja ccache")

        if platform.machine() == 'arm64':
            # Homebrew's bison is new enough here, but it is keg-only, so
            # expose it to later workflow steps via GITHUB_PATH.
            run_cmd("brew install bison")
            bison_prefix = subprocess.check_output(
                ['brew', '--prefix', 'bison'], text=True
            ).strip()
            github_path = os.environ.get('GITHUB_PATH')
            if github_path:
                with open(github_path, 'a') as f:
                    f.write(f"{bison_prefix}/bin\n")
        else:
            logger.info(f"Building Bison {BISON_VERSION}...")
            tarball = download_bison()
            run_cmd(['tar', '-xf', tarball])
            run_cmd("./configure --disable-nls", cwd=f"bison-{BISON_VERSION}")
            run_cmd(f"make -j{os.cpu_count() or 2}", cwd=f"bison-{BISON_VERSION}")
            run_cmd("sudo make install", cwd=f"bison-{BISON_VERSION}")

    elif ctx.is_linux:
        logger.info("Linux detected. Installing via apt-get.")
        run_cmd("sudo apt-get update")
        packages = [
            "ccache",
            "ninja-build",
            "build-essential",
            # Ubuntu 22.04's default gcc is 11, which is too old.
            "g++-12",
            "libx11-dev",
            "freeglut3-dev",
            "mesa-common-dev",
            "libssl-dev",
            "libcurl4-openssl-dev",
            "libxcursor1",
            "libasound2-dev",
            "libgtk-3-dev",
            # For nativefiledialog-extended's xdg-desktop-portal backend.
            "libdbus-1-dev",
            "flex",
            "bison",
            "elfutils",
            "libpulse-dev",
            "libfreetype6-dev",
        ]
        # multilib is x86-only; these packages don't exist on arm64 Ubuntu.
        if platform.machine() in ('x86_64', 'AMD64'):
            packages += ["gcc-multilib", "g++-multilib"]
        packages_str = " ".join(packages)
        run_cmd(f"sudo apt-get install -y {packages_str}")

    elif ctx.is_windows:
        logger.info("Windows detected. Installing via Chocolatey and vcpkg.")
        # The community Chocolatey feed intermittently answers 503/504, which choco
        # reports as "package not found". Already-installed packages are skipped on
        # the next attempt, so retrying only re-fetches what failed. Outages have
        # outlasted two minutes of retries, so back off for ~36 minutes in total.
        run_cmd(
            "choco install .github/dependencies.config -y --allow-downgrade",
            retry_delays=[60, 120, 180, 300, 300, 600, 600],
        )

        vcpkg_dir = root_dir / "vcpkg"
        vcpkg_exe = vcpkg_dir / "vcpkg.exe"
        triplet = ctx.vcpkg_triplet
        # run-vcpkg points vcpkg at its GitHub Actions cache backend, which vcpkg has
        # removed, so every build compiled these (~7 min, mostly OpenSSL). Keep built
        # packages in a folder instead; build.yml caches it.
        cache_dir = root_dir / '.vcpkg-cache'
        cache_dir.mkdir(exist_ok=True)
        env = os.environ.copy()
        env['VCPKG_BINARY_SOURCES'] = f'clear;files,{cache_dir},readwrite'
        run_cmd(
            f"{vcpkg_exe} install --triplet {triplet} curl openssl freetype", env=env
        )

    logger.info("Dependency installation complete.")


# The oldest macOS the mac packages support. Without this, binaries inherit
# the build machine's OS version as their minimum and refuse to launch on
# anything older. The website's "Supported operating systems" section should
# be kept in sync.
MAC_DEPLOYMENT_TARGET = "12.0"

OPENSSL_VERSION = "3.5.7"
OPENSSL_SHA256 = "a8c0d28a529ca480f9f36cf5792e2cd21984552a3c8e4aa11a24aa31aeac98e8"


def build_mac_openssl(arch: str) -> Path:
    """Build a static OpenSSL for the given arch, returning an install prefix
    usable as OPENSSL_ROOT_DIR.

    Used by mac universal builds. Homebrew no longer publishes x86_64
    bottles, so a from-source build is the only way to get an x86_64 OpenSSL
    on the arm64 runners. The native slice uses this too so both slices carry
    the same version - and unlike Homebrew's, this build reads CA
    certificates from /etc/ssl, which exists on every mac.
    """
    install_dir = tmp_dir / f"openssl-{arch}"
    if (install_dir / "lib/libssl.a").exists():
        return install_dir

    tarball = tmp_dir / f"openssl-{OPENSSL_VERSION}.tar.gz"
    if not tarball.exists():
        tmp_dir.mkdir(parents=True, exist_ok=True)
        url = f"https://github.com/openssl/openssl/releases/download/openssl-{OPENSSL_VERSION}/openssl-{OPENSSL_VERSION}.tar.gz"
        run_cmd(['curl', '-sfL', '-o', tarball, url])

    digest = hashlib.sha256(tarball.read_bytes()).hexdigest()
    if digest != OPENSSL_SHA256:
        logger.error(f"openssl tarball sha256 mismatch: {digest}")
        sys.exit(1)

    src_dir = tmp_dir / f"openssl-src-{arch}"
    src_dir.mkdir(parents=True, exist_ok=True)
    run_cmd(['tar', '-xf', tarball, '-C', src_dir, '--strip-components', '1'])

    run_cmd(
        [
            './Configure',
            f'darwin64-{arch}-cc',
            'no-shared',
            'no-tests',
            f'--prefix={install_dir}',
            '--openssldir=/etc/ssl',
            '--libdir=lib',
            # Match the deployment target of the binaries this links into.
            f'-mmacosx-version-min={MAC_DEPLOYMENT_TARGET}',
        ],
        cwd=src_dir,
    )
    run_cmd(['make', f'-j{os.cpu_count()}'], cwd=src_dir)
    # install_sw skips the (slow, unneeded) docs.
    run_cmd(['make', 'install_sw'], cwd=src_dir)
    return install_dir


# Thin Mach-O magic numbers (little-endian on disk), 64-bit and 32-bit.
MACHO_THIN_MAGICS = {b'\xcf\xfa\xed\xfe', b'\xce\xfa\xed\xfe'}


def is_thin_macho(path: Path) -> bool:
    if path.is_symlink() or not path.is_file():
        return False
    try:
        with path.open('rb') as f:
            return f.read(4) in MACHO_THIN_MAGICS
    except OSError:
        return False


def strip_build_tree_rpaths(path: Path):
    """Remove LC_RPATH entries pointing into the build tree.

    The slices of a universal build carry rpaths naming their own build
    folders, and install_name_tool can only delete an rpath present in every
    slice of a fat file - so this must run on the thin binaries, before
    merging. (Otherwise fixup_bundle fails at package time when it tries to
    clean them up.) They are meaningless outside the build tree anyway; the
    packaging step adds the install rpath the app needs.
    """
    out = subprocess.check_output(['otool', '-l', str(path)], text=True)
    rpaths = set(re.findall(r'^\s+path (.+) \(offset \d+\)$', out, re.MULTILINE))
    for rpath in sorted(rpaths):
        if rpath.startswith(str(root_dir)):
            run_cmd(['install_name_tool', '-delete_rpath', rpath, path])


def merge_mac_binaries(primary_dir: Path, secondary_dir: Path):
    """lipo-merge every Mach-O in secondary_dir into its counterpart in primary_dir.

    This covers the executables and dylibs that get packaged, and also the
    debug info inside the .dSYM bundles next to them (dsymutil's DWARF
    companion files are Mach-O too), so the sentry debug info upload from
    primary_dir covers both architectures.
    """
    merged = []
    for path in sorted(primary_dir.rglob('*')):
        if not is_thin_macho(path):
            continue
        other = secondary_dir / path.relative_to(primary_dir)
        if not is_thin_macho(other):
            continue
        if not any(part.endswith('.dSYM') for part in path.parts):
            strip_build_tree_rpaths(path)
            strip_build_tree_rpaths(other)
        run_cmd(['lipo', '-create', path, other, '-output', path])
        merged.append(path)

    if not merged:
        logger.error(f"No binaries to merge found in {primary_dir}")
        sys.exit(1)

    logger.info(f"Created {len(merged)} universal binaries.")
    run_cmd(['lipo', '-info', merged[0]])


@command("build", help="Configure and build the project")
@argument("--no-cache", dest="cache", action="store_false", help="Disable ccache")
@argument("--official", action="store_true", help="Mark as an official build")
@argument("--test-runner", action="store_true", help="Include base_test_runner target")
def build(ctx: CiContext, args):
    logger.info(
        f"Starting build process (Config: {ctx.config}, Compiler: {ctx.compiler})..."
    )

    env = os.environ.copy()

    if args.cache:
        env['CCACHE_BASEDIR'] = str(root_dir)
        env['CCACHE_DIR'] = str(root_dir / '.ccache')
        # One RelWithDebInfo build is ~400M of objects. Below that, the cache evicts
        # entries the same build needs.
        env['CCACHE_MAXSIZE'] = '800M'
        env['CCACHE_SLOPPINESS'] = 'time_macros'
    else:
        logger.info("Cache disabled.")
        env['CCACHE_DISABLE'] = '1'

    if ctx.compiler == 'gcc':
        logger.info("Forcing GCC compiler paths.")
        env['CC'] = 'gcc-12'
        env['CXX'] = 'g++-12'

    cmake_toolchain = None
    if ctx.is_windows:
        triplet = ctx.vcpkg_triplet
        cmake_toolchain = root_dir / 'vcpkg/scripts/buildsystems/vcpkg.cmake'

    targets = ['zplayer', 'zeditor', 'zscript', 'zlauncher']
    if ctx.is_windows:
        targets.append('zupdater')
    if args.test_runner:
        targets.append('base_test_runner')
    targets_str = " ".join(targets)

    configure_signatures(ctx)

    is_official = str(args.official).lower()
    wants_tests = str(args.test_runner).lower()
    # A mac universal build compiles the host architecture into `build`, the
    # other architecture into `build-<arch>`, and lipo-merges the second into
    # the first. A single configure with both archs in CMAKE_OSX_ARCHITECTURES
    # is not supported - see "Universal (multi-arch) mac binaries" in the root
    # CMakeLists.txt.
    build_dirs = [("build", [])]
    if ctx.is_mac and ctx.arch == 'universal':
        native_arch = platform.machine()
        other_arch = 'x86_64' if native_arch == 'arm64' else 'arm64'
        # Each slice links its own arch's OpenSSL statically. Dynamic linking
        # would reference a Homebrew dylib the user won't have - today that
        # is papered over by fixup_bundle copying the dylib into the app, but
        # Homebrew has no x86_64 libraries on an arm64 host at all, so both
        # slices instead use a from-source static build.
        build_dirs = [
            (
                "build",
                [
                    "-DOPENSSL_USE_STATIC_LIBS=TRUE",
                    f"-DOPENSSL_ROOT_DIR={build_mac_openssl(native_arch)}",
                ],
            ),
            (
                f"build-{other_arch}",
                [
                    f"-DCMAKE_OSX_ARCHITECTURES={other_arch}",
                    "-DOPENSSL_USE_STATIC_LIBS=TRUE",
                    f"-DOPENSSL_ROOT_DIR={build_mac_openssl(other_arch)}",
                ],
            ),
        ]

    if args.cache:
        run_cmd("ccache -z", env=env)

    for build_dir, extra_config_args in build_dirs:
        logger.info(f"Running CMake configure ({build_dir})...")
        cmake_config_cmd = [
            "cmake",
            "-S",
            ".",
            "-B",
            build_dir,
            "-G",
            "Ninja Multi-Config",
            "-DCOPY_RESOURCES=OFF",
            f"-DZC_OFFICIAL={is_official}",
            f"-DZC_VERSION={ctx.release_version}",
            f"-DRELEASE_PLATFORM={ctx.platform_label}",
            "-DRELEASE_CHANNEL=3",
            f"-DREPO={ctx.repo}",
            # Every build links Sentry, like the releases, so CI covers it (for example, the
            # Windows 7 import check in package). Only official (release) builds start it or
            # upload debug info.
            "-DWANT_SENTRY=true",
            f"-DWANT_ZC_TESTS={wants_tests}",
        ]
        cmake_config_cmd.extend(extra_config_args)
        if ctx.is_mac:
            cmake_config_cmd.append(
                f"-DCMAKE_OSX_DEPLOYMENT_TARGET={MAC_DEPLOYMENT_TARGET}"
            )
        if ctx.is_windows:
            cmake_config_cmd.append("-DCMAKE_WIN32_EXECUTABLE=1")
        if ctx.is_linux and not args.official:
            # Enable DCHECK in CI on Linux for testing.
            cmake_config_cmd.append("-DCMAKE_CXX_FLAGS=-DDCHECK_IS_ON")
        if cmake_toolchain:
            cmake_config_cmd.append(f"-DCMAKE_TOOLCHAIN_FILE={cmake_toolchain}")
            cmake_config_cmd.append(f"-DVCPKG_TARGET_TRIPLET={triplet}")
        if args.cache:
            cmake_config_cmd.extend(
                [
                    "-DCMAKE_C_COMPILER_LAUNCHER=ccache",
                    "-DCMAKE_CXX_COMPILER_LAUNCHER=ccache",
                ]
            )

        run_cmd(cmake_config_cmd, env=env)

        logger.info(f"Running CMake build ({build_dir})...")
        run_cmd(
            f"cmake --build {build_dir} --config {ctx.config} --target {targets_str} -- -k 0",
            env=env,
        )

    if args.cache:
        run_cmd("ccache -s", env=env)

    if len(build_dirs) > 1:
        logger.info("Merging builds into universal binaries...")
        merge_mac_binaries(
            root_dir / "build" / ctx.config,
            root_dir / build_dirs[1][0] / ctx.config,
        )

    logger.info("Verifying source tree integrity...")
    run_cmd("git diff --cached --exit-code")
    logger.info("Build completed successfully.")


@command("package", help="Package the built artifacts")
@argument("--packages-dir")
@argument("--debug-info", action="store_true", help="Include debug info")
def package(ctx: CiContext, args):
    logger.info(f"Starting packaging process (Config: {ctx.config})...")

    if ctx.is_windows:
        package_name = f"{ctx.release_version}-windows-{ctx.arch_label}.zip"
    elif ctx.is_mac:
        if ctx.arch == 'universal':
            package_name = f"{ctx.release_version}-mac-universal.dmg"
        else:
            package_name = f"{ctx.release_version}-mac.dmg"
    elif ctx.is_linux:
        package_name = f"{ctx.release_version}-linux-{ctx.arch}.tar.gz"
    else:
        package_name = f"{ctx.release_version}-unknown.zip"

    logger.info(f"Target package name: {package_name}")

    packages_dir = Path(args.packages_dir)
    packages_dir.mkdir(exist_ok=True)

    if ctx.config == 'Coverage':
        logger.info("Packaging Coverage build...")
        build_dir = root_dir / "build"
        tmp_src_dir = build_dir / "tmp-src/parser"
        tmp_src_dir.mkdir(parents=True, exist_ok=True)

        shutil.copy(root_dir / "src/parser/lex.yy.cpp", tmp_src_dir)
        shutil.copy(root_dir / "src/parser/y.tab.cpp", tmp_src_dir)
        shutil.copy(root_dir / "src/parser/y.tab.hpp", tmp_src_dir)

        run_cmd(
            "tar czpvf build.tar.gz * --preserve-permissions", cwd=build_dir, shell=True
        )
        shutil.move(build_dir / "build.tar.gz", packages_dir / "build.tar.gz")

    build_dir = root_dir / "build"
    package_output_dir = build_dir / "package_output"
    package_output_dir.mkdir(parents=True, exist_ok=True)

    cpack_cmd = [
        "cpack",
        "--verbose",
        "-C",
        ctx.config,
        "-D",
        f"CPACK_PACKAGE_DIRECTORY={package_output_dir.absolute()}",
    ]
    if args.debug_info:
        cpack_cmd.extend(
            [
                "-D",
                # Mac gets a dSYM bundle; Windows gets the .pdb files; Linux has
                # nothing like it, so just skip stripping there.
                "CPACK_CUSTOM_INSTALL_VARIABLES=MAC_CREATE_DEBUG_SYMBOLS_BUNDLE=TRUE;ZC_KEEP_SYMBOLS=TRUE",
            ]
        )

    run_cmd(cpack_cmd, cwd=build_dir)

    # Move and rename the generated artifact.
    files = [f for f in package_output_dir.iterdir() if f.is_file()]
    if not files:
        logger.error(f"No package found in {package_output_dir}")
        sys.exit(1)

    ext = Path(package_name).suffix
    target_file = next((f for f in files if f.name.endswith(ext)), files[0])
    dest_path = packages_dir / package_name
    shutil.move(target_file, dest_path)
    logger.info(f"Moved {target_file.name} to {dest_path}")

    # Windows 7 can't start an exe that imports a function it doesn't have. There is no arm64
    # Windows 7.
    if ctx.is_windows and ctx.arch != 'arm64':
        logger.info("Checking that the package's OS imports exist on Windows 7...")
        run_python_cmd([root_dir / "scripts/check_windows_imports.py", dest_path])

    logger.info("Packaging complete.")


# -----------------------------------------------------------------------------
# test.yml
# -----------------------------------------------------------------------------


@command("extract-package", help="Unpack build artifact for testing")
@argument("--package", required=True)
@argument("--artifact-name")
def extract_package(ctx: CiContext, args):
    logger.info(f"Extracting package for testing (Config: {ctx.config})...")

    if ctx.config == 'Coverage':
        logger.info("Extracting Coverage tarball...")
        (root_dir / "build").mkdir(exist_ok=True)
        run_cmd(f'tar -xvzf "{Path(args.artifact_name) / "build.tar.gz"}" -C build')
        shutil.copytree(
            root_dir / "build/tmp-src", root_dir / "src", dirs_exist_ok=True
        )

    extract_dir = ctx.build_folder_base
    extract_dir.mkdir(parents=True, exist_ok=True)
    package_path = Path(args.package)

    if ctx.is_windows:
        logger.info("Windows detected. Extracting via 7z.")
        run_cmd(['7z', 'x', package_path.absolute()], cwd=extract_dir)

    elif ctx.is_mac:
        logger.info("macOS detected. Mounting dmg and copying app contents.")
        run_cmd(f"hdiutil attach -mountpoint .tmp/zc-mounted '{package_path}'")
        shutil.copytree(
            ".tmp/zc-mounted/ZQuest Classic.app",
            extract_dir / "ZQuest Classic.app",
            dirs_exist_ok=True,
        )
        if Path(".tmp/zc-mounted/ZQuest Classic.app.dSYM").exists():
            shutil.copytree(
                ".tmp/zc-mounted/ZQuest Classic.app.dSYM",
                extract_dir / "ZQuest Classic.app.dSYM",
                dirs_exist_ok=True,
            )
        else:
            logger.warning("Missing ZQuest Classic.app.dSYM")
        run_cmd("hdiutil unmount .tmp/zc-mounted")

    elif ctx.is_linux:
        logger.info("Linux detected. Extracting tarball.")
        run_cmd(f'tar -xvzf "{package_path}" -C "{extract_dir}"')

    logger.info(f"Package ready. Target binary dir is: {ctx.get_binary_dir()}")


@command("replay-tests", help="Run ZC replay tests")
# Omitted when running locally (e.g. tests/test_ci.py).
@argument("--runs-on")
@argument("--run-id", default="local")
@argument("--shard")
@argument("--extra-args", default="")
@argument("--no-jit", action="store_true")
@argument("--no-optimize-zasm", action="store_true")
def replay_tests(ctx: CiContext, args):
    logger.info("Preparing to run replay tests...")

    binary_dir = ctx.get_binary_dir()
    test_results_dir = tmp_dir / f"test_results/{args.run_id}"
    if args.no_jit:
        test_results_dir = test_results_dir.with_name(f"{test_results_dir.name}-nojit")
    if args.no_optimize_zasm:
        test_results_dir = test_results_dir.with_name(
            f"{test_results_dir.name}-nooptimizezasm"
        )
    test_results_dir.mkdir(parents=True, exist_ok=True)

    base_cmd = [
        'tests/run_replay_tests.py',
        f'--build_folder={binary_dir}',
        f'--build_type={ctx.config}',
        f'--test_results_folder={test_results_dir}',
        '--retries=1',
    ]
    if args.runs_on:
        base_cmd.append(f'--ci={args.runs_on}_{ctx.arch}')

    if args.shard:
        base_cmd.append(f"--shard={args.shard}")

    if args.no_jit:
        logger.info("Running some replays with JIT disabled.")
        base_cmd.extend(
            [
                "--filter=playground",
                "--filter=keys.zplay",
                "--filter=yuurand_riviere.zplay",
                "--filter=crucible_quest_short",
                "--no-jit",
                "--no-headless",
            ]
        )

    if args.no_optimize_zasm:
        logger.info("Running some replays with the ZASM optimizer disabled.")
        base_cmd.extend(
            [
                "--filter=playground",
                "--filter=keys.zplay",
                "--filter=yuurand_riviere.zplay",
                "--filter=crucible_quest_short",
                "--no-optimize-zasm",
            ]
        )

    if args.extra_args:
        logger.info(f"Applying extra arguments: {args.extra_args}")
        extra_args = shlex.split(args.extra_args)

        # Ignore any extra filter args if a fixed replay subset was selected.
        if args.no_jit or args.no_optimize_zasm:
            while "--filter" in extra_args:
                idx = extra_args.index("--filter")
                del extra_args[idx : idx + 2]

        base_cmd.extend(extra_args)

    run_python_cmd(base_cmd)


@command("unit-tests", help="Run Python unit test suite")
def unit_tests(ctx: CiContext, args):
    logger.info("Running Python unit test suite...")

    env = os.environ.copy()
    env['BUILD_FOLDER'] = str(ctx.get_binary_dir())
    # Tests that shell out to run_replay_tests.py need this to pick the right
    # timeouts and duration estimates (the build folder name alone doesn't
    # reveal the config in CI).
    env['BUILD_TYPE'] = ctx.config
    env['CXX'] = ctx.compiler

    if ctx.config != 'Coverage':
        logger.info("Updating auto script tests...")
        run_python_cmd(
            "tests/update_auto_script_tests.py",
            env=env,
        )

    logger.info("Discovering and running unittests...")
    run_python_cmd("-m unittest discover tests", env=env)

    logger.info("Running pytest unit tests...")
    run_python_cmd("-m pytest tests/test_replay_harness.py", env=env)


# -----------------------------------------------------------------------------
# coverage.yml
# -----------------------------------------------------------------------------


@command("coverage", help="Generate coverage report")
def coverage(ctx: CiContext, args):
    logger.info("Generating coverage report...")
    env = os.environ.copy()
    env['GCOV'] = "llvm-cov-14 gcov"
    run_cmd("bash tests/generate_coverage_report.sh", env=env)


# -----------------------------------------------------------------------------
# compare.yml
# -----------------------------------------------------------------------------


def extract_nested_archives(src_dir: Path):
    """Extracts downloaded zips, and then any inner tar files."""
    for filepath in src_dir.rglob("*.zip"):
        with zipfile.ZipFile(filepath, 'r') as zip_ref:
            # Extract to a folder with the same name as the zip (minus extension).
            extract_dir = filepath.parent / filepath.stem
            zip_ref.extractall(extract_dir)

    # These come from the failing run, which may be a pull request from a fork.
    # The 'data' filter rejects members that would land outside the folder.
    for tar_path in src_dir.rglob("*.tar"):
        with tarfile.open(tar_path, 'r') as tar_ref:
            tar_ref.extractall(tar_path.parent, filter='data')


@command("compare-replays", help="Compare replays and notify Discord")
@argument("--run-id", required=True, help="Current GitHub Run ID")
@argument("--ref-name", default="unknown", help="Branch name for discord thread")
@argument("--actor", default="unknown", help="GitHub Actor for discord notification")
def compare_replays(ctx: CiContext, args):
    logger.info("Starting replay comparison process...")
    token = os.environ.get("GITHUB_TOKEN")
    surge_token = os.environ.get("SURGE_TOKEN")
    discord_webhook = os.environ.get("REPLAY_FAILURE_DISCORD_WEBHOOK")

    if not token:
        logger.error("GITHUB_TOKEN environment variable is required.")
        sys.exit(1)

    results_dir = root_dir / "test-results"
    results_dir.mkdir(exist_ok=True)

    # Fetch current run artifacts from test.yml
    logger.info(f"Fetching artifacts for current run: {args.run_id}")
    url = (
        f"https://api.github.com/repos/{ctx.repo}/actions/runs/{args.run_id}/artifacts"
    )
    headers = {
        'Authorization': f'Bearer {token}',
        'Accept': 'application/vnd.github.v3+json',
    }

    try:
        # The default page is 30, and the builds, replay shards, unit tests and
        # uploaded-replay shards of one run add up to more than that.
        response = requests.get(url, headers=headers, params={'per_page': 100})
        response.raise_for_status()
        data = response.json()
    except requests.RequestException as e:
        logger.error(f"GitHub API Error: {e}")
        sys.exit(1)

    artifacts = [
        a for a in data.get('artifacts', []) if a['name'].startswith('replays-')
    ]
    if not artifacts:
        logger.error("No test_results found. Exiting.")
        sys.exit(1)

    for artifact in artifacts:
        logger.info(f"Downloading {artifact['name']}...")
        dest = results_dir / f"{artifact['name']}.zip"
        try:
            with requests.get(
                artifact['archive_download_url'], headers=headers, stream=True
            ) as r:
                r.raise_for_status()
                with open(dest, 'wb') as f:
                    shutil.copyfileobj(r.raw, f)
        except requests.RequestException as e:
            logger.error(f"Failed to download artifact {artifact['name']}: {e}")
            sys.exit(1)

    extract_nested_archives(results_dir)

    # Collect baseline via run_test_workflow.py. The scripts read the token
    # from GITHUB_TOKEN, which keeps it off their command lines.
    gh_out_file = root_dir / ".tmp/github_output.txt"
    gh_out_file.parent.mkdir(parents=True, exist_ok=True)
    gh_out_file.write_text("")

    env = os.environ.copy()
    env['GITHUB_OUTPUT'] = str(gh_out_file.absolute())

    # The baseline is the latest passing CI run of the branch the failing run
    # belongs to (main, a release branch, or a PR's base branch).
    run_python_cmd(
        f"tests/run_test_workflow.py --test_results {results_dir} --baseline_for_run {args.run_id} --repo {ctx.repo}",
        env=env,
    )

    baseline_run_id = None
    for line in gh_out_file.read_text().splitlines():
        if "baseline_run_id=" in line:
            baseline_run_id = line.strip().split("=", 1)[1]

    if not baseline_run_id:
        logger.error("Failed to capture baseline_run_id")
        sys.exit(1)

    # Generate Report via compare_replays.py
    run_python_cmd(
        f"tests/compare_replays.py --workflow_run {baseline_run_id} --local {results_dir} --repo {ctx.repo}"
    )

    # Upload to surge.sh
    report_dir = root_dir / "tests/compare-report"
    domain = f"zc-replay-compare-{args.run_id}.surge.sh"

    if surge_token:
        logger.info("Deploying report to Surge...")
        env['SURGE_TOKEN'] = surge_token
        run_cmd(f"npx surge@0.23.1 {report_dir} {domain}", env=env)
        report_url = f"https://{domain}"
    else:
        report_url = "No deployment (missing SURGE_TOKEN)"

    # Notify via Discord
    if discord_webhook:
        try:
            webhook = discord.SyncWebhook.from_url(discord_webhook)
            webhook.send(
                f"Report: {report_url}\nCI: https://github.com/{ctx.repo}/actions/runs/{args.run_id}\nActor: {args.actor}",
                thread_name=f"Replay tests failed for {args.ref_name}",
                wait=True,
            )
        except ImportError:
            logger.error("The 'discord' python package is missing.")


# -----------------------------------------------------------------------------
# CLI Entry Point
# -----------------------------------------------------------------------------


# A shard of the uploaded replays, by its job name (which ends "Replay uploads
# N/6"; their report job, "Replay uploads report", is not one).
def _is_replay_uploads_shard(job: dict) -> bool:
    return re.search(r'Replay uploads \d+/\d+$', job['name']) is not None


# The latest run of a branch that can be the compare baseline for the uploaded
# replays, and its build artifact. They must have passed there: their baselines
# are refreshed separately from the test suite's, so the run's overall
# conclusion says nothing about them.
def _find_baseline_run_for_replay_uploads(
    gh, repo_str, branch, workflow_file, artifact_name, before: str
):
    sys.path.append(str(root_dir / 'tests'))
    from run_test_workflow import find_workflow_run

    # The run's build artifact, if the run can be the baseline.
    def accept(run: dict):
        # Only runs that had finished when this one began (`before`, a
        # timestamp as the API gives them, which compare as text). Otherwise
        # the shards of one run, which start minutes apart, could each pick a
        # different baseline as newer runs of the branch finish.
        if run['updated_at'] > before:
            return None

        # A pull request from a fork whose branch has this branch's name is
        # listed here too. Its uploaded replay jobs pass without running a
        # replay (a fork has no key), and its build is not ours to run.
        if (run.get('head_repository') or {}).get('full_name') != repo_str:
            return None

        # The platforms that don't run the uploaded replays still list the job,
        # skipped.
        uploads_jobs = [
            job
            for job in _get_run_jobs(gh, run)
            if _is_replay_uploads_shard(job) and job['conclusion'] != 'skipped'
        ]
        if not uploads_jobs or any(
            job['conclusion'] != 'success' for job in uploads_jobs
        ):
            return None

        return next(
            (
                a
                for a in _get_run_artifacts(gh, run)
                if a['name'] == artifact_name and not a['expired']
            ),
            None,
        )

    return find_workflow_run(
        gh, repo_str, workflow_file, branch, accept, limit=40, status='completed'
    )


@command(
    "compare-replay-uploads",
    help="Re-run the failing uploaded replays of this job with a passing build of the base branch, for the compare report",
)
@argument("--runs-on", required=True)
@argument("--run-id", required=True, help="Current GitHub Run ID")
@argument("--shard", default="", help="Names this shard's summary (ex: 2/6)")
@argument("--test-results", default=str(tmp_dir / "replay_uploads_test_results"))
def compare_replay_uploads(ctx: CiContext, args):
    """Unlike the test suite's compare workflow, which has to dispatch a
    baseline run on the baseline commit, this runs in the failing job itself:
    the uploaded replays and their quests are already on disk, and the baseline
    build is the build artifact of the latest run of the base branch in which
    the uploaded replays passed. The failing replays are re-run with that build
    over the frames that differed, and both results go into the job's test
    results artifact, from which report-replay-uploads builds one compare report for
    every shard of the run.
    """
    import dataclasses

    sys.path.append(str(root_dir / 'tests'))
    sys.path.append(str(root_dir / 'scripts'))
    from github_helpers import _download_artifact
    from run_test_workflow import (
        find_baseline_branch_for_run,
        get_args_for_collect_baseline_from_test_results,
    )

    results_dir = Path(args.test_results).absolute()
    test_results_path = results_dir / 'test_results.json'
    if not test_results_path.exists():
        logger.error(f"No test results at {test_results_path}")
        sys.exit(1)

    # What this shard found, for the pull request comment (report-replay-uploads
    # gathers one of these from every shard; the quest titles are read here,
    # where the replays are on disk). Written now, so a failure of this step
    # still leaves the list of failing replays, and again with the baseline.
    shard_slug = re.sub(r'[^0-9]+', '-', args.shard).strip('-') or 'x'
    summary_dir = tmp_dir / 'replay_uploads_summary'
    summary_dir.mkdir(parents=True, exist_ok=True)
    summary = {
        'shard': args.shard,
        'run_id': args.run_id,
        'failing': _summarize_failing_uploaded_replays(test_results_path),
        'baseline': None,
        'note': None,
    }

    def write_summary():
        (summary_dir / f'shard-{shard_slug}.json').write_text(
            json.dumps(summary, indent=2), 'utf-8'
        )

    write_summary()

    # The failing replays as paths, plus the frames to snapshot around each
    # failure. Raises when every failure was a crash or a stop without a frame:
    # nothing to compare then, which is not an error of this step.
    try:
        replay_args = get_args_for_collect_baseline_from_test_results(
            [test_results_path]
        )
    except Exception as e:
        logger.warning(f"Nothing to compare: {e}")
        summary['note'] = (
            'Nothing to compare: every failure was a crash or a stop without a frame.'
        )
        write_summary()
        return

    baseline_dir = tmp_dir / 'replay_uploads_baseline'
    if baseline_dir.exists():
        shutil.rmtree(baseline_dir)
    baseline_dir.mkdir(parents=True)

    gh = _github_from_env()

    branch = find_baseline_branch_for_run(gh, ctx.repo, int(args.run_id))
    artifact_name = f'build-{args.runs_on}-{ctx.arch}-{ctx.compiler}-{ctx.config}'
    logger.info(f"Looking for a baseline build on {branch}: {artifact_name}")
    this_run = gh.get(f'repos/{ctx.repo}/actions/runs/{int(args.run_id)}')
    run, artifact = _find_baseline_run_for_replay_uploads(
        gh,
        ctx.repo,
        branch,
        'ci.yml',
        artifact_name,
        before=this_run['created_at'],
    )
    if not run:
        logger.warning(
            f"No recent CI run on {branch} passed the uploaded replays and still has {artifact_name}, so there is nothing to compare against."
        )
        summary['note'] = (
            f'No compare report: no recent run on {branch} passed the uploaded replays and still has its build.'
        )
        write_summary()
        return

    baseline_run_id = run['id']
    baseline_label = f"{branch} {run['head_sha'][:10]} (baseline)"
    logger.info(f"Baseline: run {run['id']}, {run['head_sha']}")

    artifact_dir = baseline_dir / 'artifact'
    logger.info(f"Downloading {artifact['name']}...")
    _download_artifact(gh, ctx.repo, artifact, artifact_dir)
    package = next(p for p in artifact_dir.iterdir() if p.name != 'build.tar.gz')

    baseline_ctx = dataclasses.replace(
        ctx, build_folder_base=baseline_dir / 'zc-extracted'
    )
    extract_package(
        baseline_ctx,
        argparse.Namespace(package=str(package), artifact_name=str(artifact_dir)),
    )
    baseline_bin = baseline_ctx.get_binary_dir()

    baseline_results = baseline_dir / 'test_results'
    cmd = [
        sys.executable,
        '-Xutf8',
        root_dir / 'tests/run_replay_tests.py',
        '--assert',
        f'--build_folder={baseline_bin}',
        f'--build_type={ctx.config}',
        f'--test_results_folder={baseline_results}',
        f'--root_replays_folder={tmp_dir / "replay_uploads"}',
        f'--ci={args.runs_on}_{ctx.arch}',
        '--no_report_on_failure',
        *replay_args,
    ]
    logger.info(f"Running: {shlex.join(str(c) for c in cmd)}")
    # A replay that also fails on the baseline build still gets its snapshots,
    # and the report shows it, so the exit code is not checked.
    subprocess.run(cmd)
    if not (baseline_results / 'test_results.json').exists():
        logger.error("The baseline run produced no test results")
        sys.exit(1)

    # Both runs happened on this runner, so tell them apart in the report.
    def relabel(path: Path, run_id, git_ref: str):
        test_results = json.loads(path.read_text('utf-8'))
        test_results['ci'] = True
        test_results['workflow_run_id'] = run_id
        test_results['git_ref'] = git_ref
        path.write_text(json.dumps(test_results, indent=2), 'utf-8')

    relabel(baseline_results / 'test_results.json', baseline_run_id, baseline_label)
    current_ref = (
        os.environ.get('GITHUB_REF_NAME') or os.environ.get('GITHUB_REF') or 'current'
    )
    relabel(test_results_path, args.run_id, f'{current_ref} (current)')

    summary['baseline'] = baseline_label
    write_summary()
    logger.info(
        f"Baseline results for the compare report: {baseline_results} ({baseline_label})"
    )


# The known good json's key for a local copy of an uploaded replay
# (.tmp/replay_uploads/<qst hash>/<id>-updated-main.zplay -> <qst hash>/<id>.zplay).
def _uploaded_replay_key(path: Path) -> str:
    parts = path.parts
    if 'replay_uploads' in parts:
        parts = parts[parts.index('replay_uploads') + 1 :]
    key = '/'.join(parts)
    return re.sub(r'-updated-[^./]+\.zplay$', '.zplay', key)


# How a replay failed, from its entry in a test results file.
def _describe_failure(run: dict) -> str:
    frame = run.get('failing_frame')
    if run.get('rng_desync'):
        return f'rng desync at frame {frame}'
    if frame is not None:
        return f'differs at frame {frame}'
    if run.get('exceptions'):
        # Ex: "failed w/ exit code 1", "timed out waiting for replay to start".
        return run['exceptions'][-1].splitlines()[0][:100]
    if run.get('stopped'):
        return 'stopped'
    return f'crashed (exit code {run.get("exit_code")})'


# The name of every quest in the quest database, by the hash of each of its qst
# files, which is what an uploaded replay's key starts with. From the copy of
# the database's manifest that scripts/replay_uploads.py leaves behind; empty
# without one.
def _quest_names_by_qst_hash() -> dict[str, str]:
    manifest_path = tmp_dir / 'database/manifest.json'
    if not manifest_path.exists():
        return {}
    names = {}
    for quest in json.loads(manifest_path.read_text('utf-8')).values():
        for release in quest.get('releases', []):
            for resource_hash in release.get('resourceHashes', []):
                names[resource_hash] = quest.get('name', '')
    return names


# One entry per replay that failed in the last run of a test results file: its
# key in the known good json, its quest's title (when the replay is on disk),
# and how it failed.
def _summarize_failing_uploaded_replays(test_results_path: Path) -> list[dict]:
    sys.path.append(str(root_dir / 'tests/lib'))
    import replay_helpers

    test_results = json.loads(test_results_path.read_text('utf-8'))
    quest_names = _quest_names_by_qst_hash()
    failing = []
    for run in test_results['runs'][-1]:
        if run['success']:
            continue
        path = Path(run['path'])
        key = _uploaded_replay_key(path)
        title = ''
        if path.exists():
            title = replay_helpers.read_replay_meta(path).get('qst_title', '')
        # Not every replay records its quest's title.
        title = title or quest_names.get(key.split('/')[0], '')
        failing.append(
            {
                'key': key,
                'title': title,
                'frame': run.get('failing_frame'),
                'how': _describe_failure(run),
            }
        )
    return failing


# The GitHub API client (scripts/github_helpers.py). Its results are the parsed
# JSON of the REST API: workflow runs, jobs, artifacts and pull requests are
# dicts here.
def _github_from_env():
    sys.path.append(str(root_dir / 'scripts'))
    from github_helpers import GitHub

    token = os.environ.get('GITHUB_TOKEN')
    if not token:
        logger.error("GITHUB_TOKEN environment variable is required.")
        sys.exit(1)
    return GitHub(token)


def _get_run_jobs(gh, run: dict) -> list[dict]:
    return list(gh.paginate(run['jobs_url'], list_item='jobs'))


def _get_run_artifacts(gh, run: dict) -> list[dict]:
    return list(gh.paginate(run['artifacts_url'], list_item='artifacts'))


# Identifies the one comment a pull request gets, which later runs edit rather
# than piling up a new comment per push.
REPLAY_REPORT_MARKER = '<!-- zc-replay-uploads-report -->'


def _upsert_pr_comment(gh, pr: dict, marker: str, body: str, create: bool = True):
    body = f'{marker}\n{body}'
    # A pull request's comments are its issue's.
    comments_url = pr['comments_url']
    for comment in gh.paginate(comments_url):
        # Only a comment of ours: anyone can write one that starts with the
        # marker, and the token cannot edit theirs.
        is_ours = (comment.get('user') or {}).get('type') == 'Bot'
        if is_ours and comment['body'] and comment['body'].startswith(marker):
            return gh.request('PATCH', comment['url'], json={'body': body}).json()
    if create:
        return gh.post(comments_url, {'body': body}).json()
    return None


def _replay_cell(entry: dict) -> str:
    qst_hash, _, name = entry['key'].partition('/')
    return f'`{qst_hash[:8]}…/{name[:8]}…`'


# A failure text or quest title as a markdown table cell: a | would end it.
def _table_cell(text) -> str:
    return str(text).replace('|', '\\|')


# One compare report for every uploaded replay that failed in a CI run, from
# the shards' replay-uploads-* artifacts (downloaded one directory each, tars
# extracted): each holds the shard's own test results and the baseline build's
# (see compare-replay-uploads), which are sorted into one directory per side so
# that compare_replays.py shows each side as one run. Returns the report's URL
# on surge (None when it could not be published), its directory, and, when
# there is no report, why (None otherwise).
def _build_uploads_compare_report(artifacts_dir: Path, run_id) -> tuple:
    work = tmp_dir / 'replay_report/uploads_compare'
    if work.exists():
        shutil.rmtree(work)
    _sort_uploads_results_by_side(artifacts_dir, work)
    if not (work / 'baseline').exists():
        return None, None, 'No compare report.'

    report_dir = tmp_dir / 'replay_report/uploads_compare_report'
    if report_dir.exists():
        shutil.rmtree(report_dir)
    report_dir.mkdir(parents=True)
    try:
        run_python_cmd(
            [
                'tests/compare_replays.py',
                '--local',
                work / 'baseline',
                '--local',
                work / 'current',
                '--dest',
                report_dir,
            ]
        )
    except SystemExit:
        logger.error("Building the compare report failed")
        return (
            None,
            None,
            "No compare report: building it failed, see the Replay uploads report job's log.",
        )

    report_url = None
    surge_token = os.environ.get('SURGE_TOKEN')
    if surge_token:
        domain = f"zc-replay-uploads-compare-{run_id}.surge.sh"
        env = os.environ.copy()
        env['SURGE_TOKEN'] = surge_token
        try:
            run_cmd(f"npx surge@0.23.1 {report_dir} {domain}", env=env)
            report_url = f"https://{domain}"
        except SystemExit:
            # The workflow still attaches the report to the run as an artifact.
            logger.error("Deploying the report to surge failed")
    return report_url, report_dir, None


# Moves each shard's test results directories under work/<side>/<artifact name>.
def _sort_uploads_results_by_side(artifacts_dir: Path, work: Path):
    for results_path in list(
        artifacts_dir.glob('replay-uploads-*/**/test_results.json')
    ):
        side = (
            'baseline' if 'replay_uploads_baseline' in results_path.parts else 'current'
        )
        artifact_name = results_path.relative_to(artifacts_dir).parts[0]
        dest = work / side / artifact_name
        dest.parent.mkdir(parents=True, exist_ok=True)
        shutil.move(results_path.parent, dest)


# The conclusions of a CI run's uploaded replay jobs (from _get_run_jobs),
# folded to one of: success (every job), failure (any job), none (no such job,
# or only skipped ones: the platforms that don't run the uploaded replays still
# list the job) or other (cancelled, ...).
def _replay_uploads_outcome(jobs) -> str:
    conclusions = [
        j['conclusion']
        for j in jobs
        if _is_replay_uploads_shard(j) and j['conclusion'] != 'skipped'
    ]
    if not conclusions:
        return 'none'
    if all(c == 'success' for c in conclusions):
        return 'success'
    if any(c == 'failure' for c in conclusions):
        return 'failure'
    return 'other'


@command(
    "report-replay-uploads",
    help="Build one compare report for the uploaded replays that failed in this CI run, and comment on the pull request with it",
)
@argument("--run-id", required=True, help="Current GitHub Run ID")
@argument(
    "--pr",
    type=int,
    default=0,
    help="The pull request to comment on (0: none, the report only goes to the job summary)",
)
@argument(
    "--artifacts",
    default=str(tmp_dir / "replay_report/artifacts"),
    help="Where the run's replay-uploads-* artifacts were downloaded, one directory each",
)
def report_replay_uploads(ctx: CiContext, args):
    """Runs once the jobs of a CI run are done. When uploaded replays failed,
    it builds one compare report from every shard's results and writes what
    failed, the report's link and how to accept the changes to the job summary
    and, for a pull request, to one comment on it. Later runs edit that
    comment, so a PR has at most one. What it found also goes to
    .tmp/replay_report/summary.json, for the refresh workflow.
    """
    sys.path.append(str(root_dir / 'scripts'))
    from github_helpers import extract_tars

    gh = _github_from_env()
    run = gh.get(f'repos/{ctx.repo}/actions/runs/{int(args.run_id)}')
    sha = run['head_sha'][:10]
    pr = gh.get(f'repos/{ctx.repo}/pulls/{args.pr}') if args.pr else None

    outcome = _replay_uploads_outcome(_get_run_jobs(gh, run))
    logger.info(f"Uploaded replays: {outcome}")
    if outcome != 'failure':
        if outcome == 'success' and pr:
            # Only an earlier failure's comment is worth updating, and only
            # when nothing was cancelled.
            _upsert_pr_comment(
                gh,
                pr,
                REPLAY_REPORT_MARKER,
                f'## Uploaded replays: all pass on {sha}\n\n'
                f'An earlier commit failed some of them (see this comment\'s edit history).',
                create=False,
            )
        return

    artifacts_dir = Path(args.artifacts)
    if artifacts_dir.exists():
        extract_tars(artifacts_dir)
    summaries = [
        json.loads(p.read_text('utf-8'))
        for p in sorted(
            artifacts_dir.glob('replay-uploads-*/**/replay_uploads_summary/*.json')
        )
    ]
    failing = sorted(
        (entry for s in summaries for entry in s['failing']), key=lambda f: f['key']
    )
    report_url = report_dir = report_note = None
    if failing:
        report_url, report_dir, report_note = _build_uploads_compare_report(
            artifacts_dir, run['id']
        )

    lines = [f'## Uploaded replays: {len(failing)} failed on {sha}', '']
    if not failing:
        lines.append(
            f'The jobs failed before running any replay, so there is nothing to compare. See [the run]({run["html_url"]}).'
        )
    else:
        lines += ['| Replay | Quest | Failure |', '|---|---|---|']
        for entry in failing:
            lines.append(
                f"| {_replay_cell(entry)} | {_table_cell(entry['title'])} | {_table_cell(entry['how'])} |"
            )
        lines += ['', '<details><summary>Replay keys</summary>', '']
        lines += [f"- `{entry['key']}`" for entry in failing]
        lines += ['', '</details>', '']
        baselines = sorted({s['baseline'] for s in summaries if s['baseline']})
        if report_url:
            report = f'[Compare report]({report_url}).'
        elif report_dir:
            report = f'Compare report: attached to [the run]({run["html_url"]}) as the `replay-uploads-compare-report` artifact.'
        else:
            report = report_note
        if report_dir and baselines:
            report += f" Baseline: {', '.join(baselines)}. It shows the first differing frame of each replay, and the frames around it."
        lines.append(report)
        lines += sorted({s['note'] for s in summaries if s['note']})
        lines += [
            '',
            'If every change is intended, re-record these baselines with the `Refresh uploaded replay baselines` workflow, '
            'which commits the new pins to the branch it runs on:',
            '```',
            f"gh workflow run replay-uploads-refresh.yml --ref {run['head_branch']} -f run-id={run['id']}",
            '```',
        ]

    body = '\n'.join(lines)
    logger.info(body)
    step_summary_path = os.environ.get('GITHUB_STEP_SUMMARY')
    if step_summary_path:
        with open(step_summary_path, 'a', encoding='utf-8') as f:
            f.write(body + '\n')
    if pr:
        _upsert_pr_comment(gh, pr, REPLAY_REPORT_MARKER, body)

    summary_path = tmp_dir / 'replay_report/summary.json'
    summary_path.parent.mkdir(parents=True, exist_ok=True)
    summary_path.write_text(
        json.dumps(
            {'run_id': run['id'], 'failing': failing, 'report_url': report_url},
            indent=2,
        ),
        'utf-8',
    )


@command(
    "refresh-replay-uploads",
    help="Re-record the baselines of the known good uploaded replays with the build at --build-folder, and commit the new pins",
)
@argument(
    "--summary",
    help="Re-record only the replays that failed in a CI run: the summary.json of its replay-report artifact (default: every known good replay)",
)
@argument(
    "--no-commit", action="store_true", help="Leave the refreshed json uncommitted"
)
def refresh_replay_uploads(ctx: CiContext, args):
    """Run by the refresh workflow, on the branch to commit to. Re-records with
    scripts/replay_uploads.py --refresh_known_good, which uploads the new
    baselines to the bucket and rewrites the known good json; that json is then
    committed and pushed to the branch.
    """
    known_good_path = root_dir / 'scripts/replay_uploads_known_good_replays.json'
    cmd = [
        sys.executable,
        '-Xutf8',
        root_dir / 'scripts/replay_uploads.py',
        '--refresh_known_good',
        '--build_folder',
        ctx.get_binary_dir(),
    ]
    before = json.loads(known_good_path.read_text('utf-8'))
    if args.summary:
        summary = json.loads(Path(args.summary).read_text('utf-8'))
        keys = sorted({entry['key'] for entry in summary['failing']})
        # The summary comes from another run's artifact: take from it only the
        # names of replays this branch knows.
        unknown = [key for key in keys if key not in before]
        if unknown:
            logger.error(f"Not known good replays on this branch: {unknown}")
            sys.exit(1)
        if not keys:
            logger.info(
                f"No uploaded replay failed in run {summary['run_id']}, nothing to refresh"
            )
            return
        for key in keys:
            cmd += ['--only', key]

    logger.info(f"Running: {shlex.join(str(c) for c in cmd)}")
    if subprocess.run(cmd).returncode != 0:
        logger.error(
            "Re-recording failed: some replay no longer plays through, which is a bug to look into, not an intended change."
        )
        sys.exit(1)

    after = json.loads(known_good_path.read_text('utf-8'))
    moved = sorted(k for k in after if after[k] != before.get(k))
    if not moved:
        logger.info("Every replay re-recorded to the same baseline, nothing to commit")
        return
    what = f'{len(moved)} uploaded replay baseline{"s" if len(moved) != 1 else ""}'
    if args.no_commit:
        logger.info(f"Refreshed {what}, left uncommitted")
        return

    branch = os.environ.get('GITHUB_REF_NAME')
    if not branch:
        logger.error("No branch to commit to (GITHUB_REF_NAME is not set)")
        sys.exit(1)
    message_path = tmp_dir / 'replay_uploads_refresh_commit.txt'
    message_path.write_text(
        '\n'.join(
            [
                f'test!: refresh {what}',
                '',
                "Re-recorded with this branch's build.",
                '',
                *moved,
            ]
        )
        + '\n',
        'utf-8',
    )
    run_cmd(['git', 'config', 'user.name', 'github-actions[bot]'])
    run_cmd(
        [
            'git',
            'config',
            'user.email',
            '41898282+github-actions[bot]@users.noreply.github.com',
        ]
    )
    run_cmd(['git', 'add', str(known_good_path)])
    run_cmd(['git', 'commit', '-F', str(message_path)])
    run_cmd(['git', 'push', 'origin', f'HEAD:refs/heads/{branch}'])
    logger.info(f"Refreshed {what}, committed on {branch}")


def main():
    parser = argparse.ArgumentParser(description="ZQuest Classic CI Script")
    subparsers = parser.add_subparsers(dest="command", required=True)

    # Global/Shared arguments for all subparsers
    parent = argparse.ArgumentParser(add_help=False)
    parent.add_argument(
        "--arch",
        default="x64",
        help="Architecture (x64, win32, arm64, intel, aarch64, universal)",
    )
    parent.add_argument("--compiler", default="gcc", help="Compiler (gcc, clang, msvc)")
    parent.add_argument(
        "--config", default="Release", help="Release, RelWithDebInfo, etc."
    )
    parent.add_argument("--release-version", help="Version string")
    parent.add_argument("--repo", required=True, help="Repo name")
    parent.add_argument("--build-folder", help="Target extraction directory")

    # Collect all functions decorated with @command
    commands = [
        obj
        for obj in globals().values()
        if callable(obj) and hasattr(obj, "_cli_command")
    ]

    # Register each command and its specific arguments
    for func in commands:
        sub = subparsers.add_parser(
            func._cli_command, help=func._cli_help, parents=[parent]
        )
        for name_or_flags, kwargs in getattr(func, "_cli_args", []):
            sub.add_argument(*name_or_flags, **kwargs)

    args = parser.parse_args()

    # Initialize the high-level context
    root = Path(__file__).parent.parent.parent.absolute()
    ctx = CiContext(
        arch=args.arch,
        compiler=args.compiler,
        config=args.config,
        release_version=args.release_version or "3.0.0",
        repo=args.repo,
        build_folder_base=Path(args.build_folder or "zc-extracted").absolute(),
    )

    # Dispatch to the appropriate function
    cmd_map = {func._cli_command: func for func in commands}
    cmd_map[args.command](ctx, args)


if __name__ == "__main__":
    main()
