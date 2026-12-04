import os
import platform
import shutil
import subprocess
import sys
import unittest

from pathlib import Path

is_windows = platform.system() == 'Windows'
script_dir = Path(os.path.dirname(os.path.realpath(__file__)))
root_dir = script_dir.parent
zscript_generated_sources_path = root_dir / 'docs-www/source/zscript'
docs_generated_html_path = root_dir / 'docs-www/build/html'

sys.path.append(str((root_dir / 'scripts').absolute()))
import run_target

from common import skip_unless_ci_platform


class TestDocs(unittest.TestCase):

    def setUp(self):
        self.maxDiff = None

    def test_generate_docs(self):
        if 'emscripten' in str(run_target.get_build_folder()):
            raise unittest.SkipTest('unsupported platform')
        # The docs come out the same on every platform, so one Linux and one
        # Windows runner cover this. (zscript itself is still tested on each by
        # test_zscript.)
        skip_unless_ci_platform('Linux-x64-clang', 'Windows-x64-msvc')

        if docs_generated_html_path.exists():
            shutil.rmtree(docs_generated_html_path)

        # Ensure there are no issues building the docs site, and no Sphinx
        # warnings. -W turns warnings into errors (failing the build), and
        # --keep-going collects every warning before failing instead of
        # stopping at the first.
        env = {**os.environ, 'SPHINXOPTS': '-j auto -W --keep-going'}
        subprocess.check_call(
            ['bash', root_dir / 'docs-www/update.sh'], shell=is_windows, env=env
        )

        # Very basic checks that files were generated as expected.

        n = len(list((zscript_generated_sources_path / 'classes').rglob('*.rst')))
        self.assertGreater(n, 20)

        n = len(list((zscript_generated_sources_path / 'globals').rglob('*.rst')))
        self.assertGreater(n, 10)

        n = len(list((zscript_generated_sources_path / 'libs').rglob('*.rst')))
        self.assertGreater(n, 60)

        n = len(list(docs_generated_html_path.rglob('*.html')))
        self.assertGreater(n, 100)


if __name__ == '__main__':
    unittest.main()
