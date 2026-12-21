# Makes a folder with ZScript syntax highlighting for other websites, such as PureZC's
# "View Script" popup: the docs site's highlight.js grammar, with the engine's type names
# built in. See docs-www/zscript-highlight/README.md, which goes in the folder too.
#
#   uv run python scripts/build_zscript_highlight.py --out .tmp/zscript-highlight

import argparse
import json
import shutil
import subprocess
import sys

from pathlib import Path

root_dir = Path(__file__).resolve().parent.parent
static_dir = root_dir / 'docs-www/source/_static'
package_dir = root_dir / 'docs-www/zscript-highlight'

sys.path.append(str(root_dir / 'docs-www/source/extensions'))
from zscript_symbols import find_zscript_symbols

parser = argparse.ArgumentParser()
parser.add_argument('--out', type=Path, required=True, help='Folder to write the files to')
args = parser.parse_args()

commit = subprocess.check_output(
    ['git', 'rev-parse', '--short', 'HEAD'], cwd=root_dir, encoding='utf-8'
).strip()
grammar = (static_dir / 'zscript_grammar.js').read_text(encoding='utf-8')
symbols = json.dumps(find_zscript_symbols(), indent='\t')

js = f'''/*!
 * ZScript for highlight.js 11. From ZQuest Classic (commit {commit}), under the GNU GPL v3:
 * https://github.com/ZQuestClassic/ZQuestClassic
 *
 * Load this after highlight.js. It adds the 'zscript' language (also 'zs' and 'zh').
 * See README.md.
 */
(function () {{
'use strict';

{grammar}
// The engine's types and global objects.
const SYMBOLS = {symbols};

function register(hljs) {{
	// The 'zs' grammar is named ZScript, and has the aliases 'zs' and 'zh'.
	// Without disableAutodetect, highlight.js would take code in other languages for ZScript,
	// if the page doesn't say what language it is.
	hljs.registerLanguage('zscript', hljs => ({{
		...zscriptLanguage(hljs, 'zs', {{ symbols: SYMBOLS }}),
		disableAutodetect: true
	}}));
}}

// For a highlight.js that isn't the global one: zscriptHighlight.register(myHljs).
window.zscriptHighlight = {{ register }};
if (window.hljs)
	register(window.hljs);
}})();
'''

out = args.out
out.mkdir(parents=True, exist_ok=True)
(out / 'zscript-highlight.js').write_text(js, encoding='utf-8')
for name in ['zscript-highlight.css', 'demo.html', 'README.md']:
    shutil.copy(package_dir / name, out / name)
shutil.copy(static_dir / 'highlight-11.12.0.min.js', out / 'highlight.min.js')
print(f'Wrote {out}')
