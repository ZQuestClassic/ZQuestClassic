import argparse
import hashlib
import logging
import os
import platform
import re
import shlex
import shutil
import subprocess
import sys
import time

from dataclasses import dataclass
from pathlib import Path
from typing import Callable, Optional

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
    release_tag: str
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


def remove_lines_containing(path: Path, text: str):
    with path.open(newline='') as f:
        lines = f.read().splitlines(keepends=True)
    path.write_text(''.join(line for line in lines if text not in line), newline='')


def configure_signatures(ctx: CiContext, args):
    """Writes the signature headers and version defines for a release build."""
    logger.info(f"Configuring signatures for compiler: {ctx.compiler}")

    sigs_dir = root_dir / "src/metadata/sigs"
    (sigs_dir / "devsig.h.sig").write_text(
        '#define DEV_SIGNOFF "Build_Script"\n#define __TIMEZONE__ "UTC"\n\n',
        newline='\n',
    )

    if ctx.compiler == 'msvc':
        lines = [
            '#define V_ZC_COMPILERSIG 1',
            '#define COMPILER_V_FIRST 19',
            '#define COMPILER_V_SECOND 32',
            '#define COMPILER_V_THIRD 31332',
            '#define COMPILER_V_FOURTH 0',
            '#define COMPILER_NAME "MSVC"',
            '#define COMPILER_VERSION "v17, 2022"',
        ]
    elif ctx.compiler == 'clang':
        lines = [
            '#define V_ZC_COMPILERSIG 1',
            '#define COMPILER_V_FIRST __clang_major__',
            '#define COMPILER_V_SECOND __clang_minor__',
            '#define COMPILER_V_THIRD __clang_patchlevel__',
            '#define COMPILER_V_FOURTH 0',
            '#define COMPILER_NAME "clang"',
            '#define COMPILER_VERSION __clang_version__',
        ]
    else:
        # gcc is not used for releases.
        logger.error(f"Unsupported compiler for a release build: {ctx.compiler}")
        sys.exit(1)

    (sigs_dir / "compilersig.h.sig").write_text(
        '\n' + '\n'.join(lines) + '\n\n', newline='\n'
    )

    versionsig = root_dir / "src/metadata/versionsig.h"
    if args.number:
        remove_lines_containing(versionsig, 'V_ZC_THIRD')
        with versionsig.open('a', newline='\n') as f:
            f.write(f'#define V_ZC_THIRD {args.number}\n')

    remove_lines_containing(versionsig, 'ZC_IS_NIGHTLY')
    with versionsig.open('a', newline='\n') as f:
        f.write(f'#define ZC_IS_NIGHTLY {0 if args.full_release else 1}\n')

    remove_lines_containing(versionsig, 'ZC_IS_PRERELEASE')
    with versionsig.open('a', newline='\n') as f:
        f.write(f'#define ZC_IS_PRERELEASE {1 if args.prerelease else 0}\n')
        f.write('\n')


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


CCACHE_VERSION = "4.14.4"
CCACHE_DARWIN_SHA256 = "de1429cbcd37d761c5b01153aa99f6f7df7b9a6796d0bd6661bea72782954c72"


def install_mac_ccache():
    """Install ccache's own universal macOS binary and put it on PATH for
    later workflow steps.

    Homebrew no longer publishes x86_64 bottles, so on the Intel runners
    `brew install ccache` builds ccache and its whole dependency tree
    (LLVM, Python, Rust, ...) from source, which takes hours.
    """
    tarball = tmp_dir / f"ccache-{CCACHE_VERSION}-darwin.tar.gz"
    tmp_dir.mkdir(parents=True, exist_ok=True)
    url = f"https://github.com/ccache/ccache/releases/download/v{CCACHE_VERSION}/{tarball.name}"
    logger.info(f"Downloading {url}")
    run_cmd(
        ['curl', '-sSfL', '--retry', '3', '--connect-timeout', '20']
        + ['--max-time', '300', '-o', str(tarball), url]
    )

    digest = hashlib.sha256(tarball.read_bytes()).hexdigest()
    if digest != CCACHE_DARWIN_SHA256:
        logger.error(f"ccache tarball sha256 mismatch: {digest}")
        sys.exit(1)

    install_dir = tmp_dir / "ccache"
    install_dir.mkdir(parents=True, exist_ok=True)
    run_cmd(
        ['tar', '-xzf', str(tarball), '-C', str(install_dir)]
        + ['--strip-components', '1', f'ccache-{CCACHE_VERSION}-darwin/ccache']
    )
    run_cmd([str(install_dir / 'ccache'), '--version'])

    github_path = os.environ.get('GITHUB_PATH')
    if github_path:
        with open(github_path, 'a') as f:
            f.write(f"{install_dir}\n")


@command("install-deps", help="Install OS-level dependencies")
def install_deps(ctx: CiContext, args):
    logger.info("Starting dependency installation...")

    if ctx.is_mac:
        logger.info("macOS detected. Installing via Homebrew.")
        # ninja is preinstalled on the Intel runner image, so there this is a
        # no-op and builds nothing from source.
        run_cmd("brew install ninja")
        install_mac_ccache()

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
            "libx11-dev",
            "libglu1-mesa-dev",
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
            "libogg-dev",
            "libvorbis-dev",
            "libpulse-dev",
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
        # removed, so every build compiled these. Keep built packages in a folder
        # instead; build.yml caches it.
        cache_dir = root_dir / '.vcpkg-cache'
        cache_dir.mkdir(exist_ok=True)
        env = os.environ.copy()
        env['VCPKG_BINARY_SOURCES'] = f'clear;files,{cache_dir},readwrite'
        run_cmd(
            f"{vcpkg_exe} install --triplet {triplet} libogg libvorbis curl", env=env
        )

    logger.info("Dependency installation complete.")


# The oldest macOS the mac packages support. Without this, binaries inherit
# the build machine's OS version as their minimum and refuse to launch on
# anything older. The website's "Supported operating systems" section should
# be kept in sync.
MAC_DEPLOYMENT_TARGET = "12.0"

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

    # Some binaries exist for one architecture only: the script JIT is x86_64
    # only, so its library (asmjit) is only built for that slice. Copy those
    # over as they are - a single-architecture library is fine, as only that
    # slice of the programs asks for it.
    for other in sorted(secondary_dir.rglob('*')):
        if not is_thin_macho(other):
            continue
        path = primary_dir / other.relative_to(secondary_dir)
        if path.exists():
            continue
        if not any(part.endswith('.dSYM') for part in other.parts):
            strip_build_tree_rpaths(other)
        path.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(other, path)
        logger.info(
            f"Copied single-architecture binary: {path.relative_to(primary_dir)}"
        )


@command("build", help="Configure and build the project")
@argument("--no-cache", dest="cache", action="store_false", help="Disable ccache")
@argument("--official", action="store_true", help="Mark as an official build")
# The following are for releases only.
@argument("--versiontype", help="Release type; makes this a release build")
@argument("--number", help="Version number (the x in 2.55.x)")
@argument("--full-release", action="store_true", help="Not a nightly")
@argument("--prerelease", action="store_true", help="Sets ZC_IS_PRERELEASE to 1")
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
        env['CC'] = 'gcc'
        env['CXX'] = 'g++'

    cmake_toolchain = None
    if ctx.is_windows:
        triplet = ctx.vcpkg_triplet
        cmake_toolchain = root_dir / 'vcpkg/scripts/buildsystems/vcpkg.cmake'

    targets = ['zplayer', 'zeditor', 'zscript', 'zlauncher']
    if ctx.is_windows:
        targets.append('zupdater')
    if ctx.config == 'Coverage':
        # Coverage builds only need zplayer.
        targets = ['zplayer']
    targets_str = " ".join(targets)

    if args.versiontype:
        configure_signatures(ctx, args)

    is_official = str(args.official).lower()
    # A mac universal build compiles the host architecture into `build`, the
    # other architecture into `build-<arch>`, and lipo-merges the second into
    # the first. A single configure with both archs in CMAKE_OSX_ARCHITECTURES
    # is not supported - see "Universal (multi-arch) mac binaries" in the root
    # CMakeLists.txt.
    build_dirs = [("build", [])]
    if ctx.is_mac and ctx.arch == 'universal':
        native_arch = platform.machine()
        other_arch = 'x86_64' if native_arch == 'arm64' else 'arm64'
        build_dirs.append(
            (f"build-{other_arch}", [f"-DCMAKE_OSX_ARCHITECTURES={other_arch}"])
        )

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
            f"-DRELEASE_TAG={ctx.release_tag}",
            f"-DRELEASE_PLATFORM={ctx.platform_label}",
            "-DRELEASE_CHANNEL=2.55",
            f"-DREPO={ctx.repo}",
            # Every build links Sentry, like the releases, so CI covers it. It never starts
            # on CI, and only release builds upload debug info (build.yml's `sentry` input).
            # Prerelease packages run outside CI and have no uploaded debug info, so they
            # leave it out.
            f"-DWANT_SENTRY={str(not args.prerelease).lower()}",
        ]
        cmake_config_cmd.extend(extra_config_args)
        if ctx.is_mac:
            cmake_config_cmd.append(
                f"-DCMAKE_OSX_DEPLOYMENT_TARGET={MAC_DEPLOYMENT_TARGET}"
            )
        if ctx.is_windows:
            cmake_config_cmd.append("-DCMAKE_WIN32_EXECUTABLE=1")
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

    package_prefix = ctx.release_tag or 'zc'
    if ctx.is_windows:
        package_name = f"{package_prefix}-windows-{ctx.arch_label}.zip"
    elif ctx.is_mac:
        if ctx.arch == 'universal':
            package_name = f"{package_prefix}-mac-universal.dmg"
        else:
            package_name = f"{package_prefix}-mac.dmg"
    elif ctx.is_linux:
        package_name = f"{package_prefix}-linux-{ctx.arch}.tar.gz"
    else:
        package_name = f"{package_prefix}-unknown.zip"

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
def replay_tests(ctx: CiContext, args):
    logger.info("Preparing to run replay tests...")

    binary_dir = ctx.get_binary_dir()
    test_results_dir = tmp_dir / f"test_results/{args.run_id}"
    if args.no_jit:
        test_results_dir = test_results_dir.with_name(f"{test_results_dir.name}-nojit")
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
                "--filter=auto/",
                "--filter=keys.zplay",
                "--no-jit",
                "--no-headless",
            ]
        )

    if args.extra_args:
        logger.info(f"Applying extra arguments: {args.extra_args}")
        extra_args = shlex.split(args.extra_args)

        # Ignore any extra filter args if a fixed replay subset was selected.
        if args.no_jit:
            while "--filter" in extra_args:
                idx = extra_args.index("--filter")
                del extra_args[idx : idx + 2]

        base_cmd.extend(extra_args)

    run_python_cmd(base_cmd)


# Whether a job of a CI run is a shard of the replays on a platform.
# Ex: "test (ubuntu-22.04, x64, clang, RelWithDebInfo) / Replays 1/6".
def is_replays_job_of(job: dict, runs_on: str, arch: str, compiler: str) -> bool:
    platform = ', '.join(re.escape(part) for part in (runs_on, arch, compiler))
    return (
        re.match(rf'test \({platform}[,)]', job['name']) is not None
        and re.search(r'/ Replays \d+/\d+$', job['name']) is not None
    )


@command(
    "collect-replay-baseline",
    help="Re-run the failing replays of this job with a passing build of the base branch, for the compare report",
)
@argument("--runs-on", required=True)
@argument("--run-id", required=True, help="Current GitHub Run ID")
@argument(
    "--test-results",
    default=str(tmp_dir / "test_results"),
    help="Where the job's replay steps left their results, one directory each",
)
@argument("--out", default=str(tmp_dir / "test_results_baseline"))
def collect_replay_baseline(ctx: CiContext, args):
    """Runs in a Replays job after a replay step failed. Re-runs the failing
    replays with the build artifact of the latest CI run of the base branch in
    which this platform's replays passed, over the frames that differed. The
    results go to --out, a directory per replay step as in --test-results, and
    leave the job as its replay-baselines-* artifact. The compare workflow
    (compare.yml on main, which runs for every branch's CI) builds its report
    from them and the job's own results.

    This is main's command of the same name, written against the GitHub API
    directly: this branch does not have main's client for it.
    """
    import dataclasses
    import io
    import json
    import zipfile

    import requests

    sys.path.append(str(root_dir / 'tests'))
    from run_test_workflow import get_args_for_collect_baseline_from_test_results

    # The failing replays, plus the frames to snapshot around each failure,
    # with the flags the step that ran them had. Raises when every failure was
    # a crash or a stop without a frame.
    to_run = []
    for path in sorted(Path(args.test_results).absolute().glob('*/test_results.json')):
        try:
            replay_args = get_args_for_collect_baseline_from_test_results([path])
        except Exception as e:
            logger.info(f"{path}: nothing to compare: {e}")
            continue
        name = path.parent.name
        if '-nojit' in name:
            replay_args.insert(0, '--no-jit')
        to_run.append((Path(args.out).absolute() / name, replay_args))
    if not to_run:
        logger.info("Nothing to compare: every failure was a crash or a stop without a frame.")
        return

    token = os.environ.get('GITHUB_TOKEN')
    if not token:
        logger.error("GITHUB_TOKEN environment variable is required.")
        sys.exit(1)
    headers = {
        'Authorization': f'Bearer {token}',
        'Accept': 'application/vnd.github+json',
    }

    def get(url, **params):
        if not url.startswith('https://'):
            url = f'https://api.github.com/{url}'
        # GitHub's API has the odd 5xx, and one should not cost the baseline.
        for attempt in range(4):
            r = requests.get(url, headers=headers, params=params, timeout=60)
            if r.status_code < 500 or attempt == 3:
                break
            time.sleep(5 * (attempt + 1))
        r.raise_for_status()
        return r

    # A pull request is compared against its base branch, anything else
    # against the branch it is on, if that is a release branch.
    this_run = get(f'repos/{ctx.repo}/actions/runs/{int(args.run_id)}').json()
    branch = 'releases/2.55'
    if this_run['event'] == 'pull_request':
        pulls = this_run['pull_requests']
        if pulls and pulls[0]['base']['ref'].startswith('releases/'):
            branch = pulls[0]['base']['ref']
    elif (this_run['head_branch'] or '').startswith('releases/'):
        branch = this_run['head_branch']

    # Whatever config that run built with: a run of the Test workflow started by
    # hand does not build with the config CI does.
    artifact_name = f'build-{args.runs_on}-{ctx.arch}-{ctx.compiler}-'
    logger.info(f"Looking for a baseline build on {branch}: {artifact_name}*")

    # The run's build artifact, if the run can be the baseline.
    def accept(run: dict):
        # Only runs that had finished when this one began (timestamps as the
        # API gives them compare as text). Otherwise the shards of one run,
        # which start minutes apart, could each pick a different baseline.
        if run['updated_at'] > this_run['created_at']:
            return None
        # A pull request from a fork whose branch has this branch's name is
        # listed here too, and its build is not ours to run.
        if (run.get('head_repository') or {}).get('full_name') != ctx.repo:
            return None
        # One platform's failure says nothing about another's replays, so a
        # run that failed can still be this platform's baseline.
        if run['conclusion'] != 'success':
            jobs = get(run['jobs_url'], per_page=100).json()['jobs']
            jobs = [
                j
                for j in jobs
                if is_replays_job_of(j, args.runs_on, ctx.arch, ctx.compiler)
            ]
            if not jobs or any(j['conclusion'] != 'success' for j in jobs):
                return None
        artifacts = get(run['artifacts_url'], per_page=100).json()['artifacts']
        return next(
            (a for a in artifacts if a['name'].startswith(artifact_name) and not a['expired']),
            None,
        )

    runs = get(
        f'repos/{ctx.repo}/actions/workflows/ci.yml/runs',
        branch=branch,
        status='completed',
        per_page=40,
    ).json()['workflow_runs']
    baseline_run = artifact = None
    for run in runs:
        artifact = accept(run)
        if artifact:
            baseline_run = run
            break
    if not baseline_run:
        logger.warning(
            f"No recent CI run on {branch} passed the replays and still has a {artifact_name}* build, so there is nothing to compare against."
        )
        return

    baseline_label = f"{branch} {baseline_run['head_sha'][:10]} (baseline)"
    logger.info(f"Baseline: run {baseline_run['id']}, {baseline_run['head_sha']}")

    build_dir = tmp_dir / 'replay_baseline_build'
    if build_dir.exists():
        shutil.rmtree(build_dir)
    artifact_dir = build_dir / 'artifact'
    logger.info(f"Downloading {artifact['name']}...")
    with zipfile.ZipFile(io.BytesIO(get(artifact['archive_download_url']).content)) as z:
        z.extractall(artifact_dir)
    package = next(p for p in artifact_dir.iterdir() if p.name != 'build.tar.gz')

    baseline_ctx = dataclasses.replace(ctx, build_folder_base=build_dir / 'zc-extracted')
    extract_package(
        baseline_ctx,
        argparse.Namespace(package=str(package), artifact_name=str(artifact_dir)),
    )

    collected = False
    for baseline_results_dir, replay_args in to_run:
        if baseline_results_dir.exists():
            shutil.rmtree(baseline_results_dir)
        cmd = [
            sys.executable,
            '-Xutf8',
            root_dir / 'tests/run_replay_tests.py',
            '--assert',
            f'--build_folder={baseline_ctx.get_binary_dir()}',
            f'--build_type={ctx.config}',
            f'--test_results_folder={baseline_results_dir}',
            f'--ci={args.runs_on}_{ctx.arch}',
            '--no_report_on_failure',
            # The auto tests quest this job generated (see tests/lib/auto_tests_qst.py),
            # not one compiled by the baseline build: the report compares how the
            # builds play the same replays of the same quests.
            '--reuse_auto_tests_qst',
            *replay_args,
        ]
        logger.info(f"Running: {shlex.join(str(c) for c in cmd)}")
        # A replay that also fails on the baseline build still gets its
        # snapshots, and the report shows it, so the exit code is not checked.
        subprocess.run(cmd)
        results_path = baseline_results_dir / 'test_results.json'
        if not results_path.exists():
            logger.error(f"The baseline run produced no test results in {baseline_results_dir}")
            continue
        # Both runs happened in this job, so tell them apart in the report.
        test_results = json.loads(results_path.read_text('utf-8'))
        test_results['ci'] = True
        test_results['workflow_run_id'] = baseline_run['id']
        test_results['git_ref'] = baseline_label
        results_path.write_text(json.dumps(test_results, indent=2), 'utf-8')
        collected = True

    if not collected:
        logger.error("The baseline run produced no test results")
        sys.exit(1)
    logger.info(f"Baseline: {baseline_label}")


@command("unit-tests", help="Run Python unit test suite")
def unit_tests(ctx: CiContext, args):
    logger.info("Running Python unit test suite...")

    env = os.environ.copy()
    env['BUILD_FOLDER'] = str(ctx.get_binary_dir())
    logger.info("Discovering and running unittests...")
    run_python_cmd("-m unittest discover tests", env=env)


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
# CLI Entry Point
# -----------------------------------------------------------------------------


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
    parent.add_argument("--release-tag", default="", help="Release tag")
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
    ctx = CiContext(
        arch=args.arch,
        compiler=args.compiler,
        config=args.config,
        release_tag=args.release_tag,
        repo=args.repo,
        build_folder_base=Path(args.build_folder or "zc-extracted").absolute(),
    )

    # Dispatch to the appropriate function
    cmd_map = {func._cli_command: func for func in commands}
    cmd_map[args.command](ctx, args)


if __name__ == "__main__":
    main()
