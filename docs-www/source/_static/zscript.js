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

// Adds a button to each code block that copies its text.
function setupCopyButtons() {
	// Browsers only allow this on https pages and localhost.
	if (!navigator.clipboard) return;

	for (const block of document.querySelectorAll('.zscript-block')) {
		const button = document.createElement('button');
		button.type = 'button';
		button.className = 'zscript-copy';

		const show = (icon, label) => {
			button.innerHTML = `<i class="${icon}" aria-hidden="true"></i>`;
			button.title = label;
			button.setAttribute('aria-label', label);
		};
		const reset = () => {
			button.classList.remove('copied');
			show('fa-regular fa-copy', 'Copy');
		};
		reset();

		let timer;
		button.addEventListener('click', async () => {
			// Leave out the hidden <error> and <warn> markers.
			const code = block.querySelector('pre').cloneNode(true);
			for (const el of code.querySelectorAll('.hljs-hidden')) el.remove();

			try {
				await navigator.clipboard.writeText(code.textContent);
				show('fa-solid fa-check', 'Copied');
			} catch {
				show('fa-solid fa-xmark', "Couldn't copy");
			}
			button.classList.add('copied');
			clearTimeout(timer);
			timer = setTimeout(reset, 1500);
		});
		block.append(button);
	}
}

document.addEventListener('DOMContentLoaded', setupCopyButtons);
