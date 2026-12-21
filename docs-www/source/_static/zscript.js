// Highlights the ZScript code on the docs site. The grammar is in zscript_grammar.js.

{
	// window.ZSCRIPT_SYMBOLS is written into each page by extensions/zscript.py.
	const options = { symbols: window.ZSCRIPT_SYMBOLS, markers: true };
	hljs.registerLanguage('zs', hljs => zscriptLanguage(hljs, 'zs', options));
	hljs.registerLanguage('zs-body', hljs => zscriptLanguage(hljs, 'zs-body', options));
}

hljs.configure({
	languageDetectRe: /\b(?:inline(?=zs\b)|custom(?=zs\b)|language-)([\w-]+)\b/,
	ignoreUnescapedHTML: true,
	languages: ['zs', 'zs-body'],
	noHighlightRe: /nohighlight/,
	cssSelector: 'code.inlinezs'
});

hljs.highlightAll();
