"""
Finds the names that the ZScript highlighter (_static/zscript_grammar.js) colors as types and
as global objects. Used by the docs extension (zscript.py) and by
scripts/build_zscript_highlight.py.
"""

import re

from pathlib import Path

include_dir = Path(__file__).resolve().parents[3] / 'resources/include'


def find_zscript_symbols() -> dict[str, list[str]]:
    """
    Names from the ZScript headers that zscript_grammar.js colors: the types (classes, enums and
    typedefs) and the global objects, such as Hero and Screen.
    """
    files = sorted((include_dir / 'bindings').glob('*.zh'))
    files += [include_dir / 'std.zh', *sorted((include_dir / 'std_zh').glob('*.zh'))]
    classes = set()
    types = set()
    globals_ = set()
    global_decls = []
    for file in files:
        text = file.read_text(encoding='utf-8', errors='replace')
        classes.update(re.findall(r'^\s*class\s+(\w+)', text, re.M))
        types.update(re.findall(r'^\s*enum\s+(\w+)', text, re.M))
        types.update(re.findall(r'^\s*(?:script\s+)?typedef\s+[\w\s]+?\s(\w+)\s*;', text, re.M))
        global_decls += re.findall(r'^(?:internal\s+)?const\s+(\w+)\s+(\w+)\s*[;=]', text, re.M)
    types |= classes
    for type_name, name in global_decls:
        # Skip constants, such as MUSIC_INHERIT.
        if type_name in classes and not name.isupper():
            globals_.add(name)
    if not classes:
        raise Exception(f'found no ZScript classes in {include_dir}')
    return {'types': sorted(types - globals_), 'globals': sorted(globals_)}
