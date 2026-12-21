# ZScript syntax highlighting

This highlights ZScript code on a web page, such as the code in a script's
"View Script" popup. It's the same highlighting as the code on
[docs.zquestclassic.com](https://docs.zquestclassic.com/), and runs on
[highlight.js](https://highlightjs.org/) 11.

Open `demo.html` in a browser to see it. It also has a short version of these
instructions.

## Files

| File | What it is |
|------|------------|
| `zscript-highlight.js` | Adds ZScript to highlight.js. |
| `zscript-highlight.css` | The colors, light and dark. |
| `highlight.min.js` | highlight.js 11.12. Skip it if your site already loads highlight.js 11. |
| `demo.html` | A page with a pretend "View Script" popup, and how to use the files. |

## Setup

Copy the files you need to your site, then add them to the page with the popup. Load
`zscript-highlight.js` after highlight.js:

```html
<link rel="stylesheet" href="zscript-highlight.css">
<script src="highlight.min.js"></script>
<script src="zscript-highlight.js"></script>
```

Put the script's code in a `<code>` element with the `language-zscript` class:

```html
<pre><code class="language-zscript">ffc script Example
{
	void run()
	{
		Waitframe();
	}
}</code></pre>
```

The code has to be the element's text, so escape it like any text you put in HTML (`<`
becomes `&lt;`, and so on), or set it with `textContent`.

Then highlight it, once the code is on the page:

```js
hljs.highlightElement(codeElement);
```

If the code is on the page when it loads, `hljs.highlightAll()` highlights every
`language-zscript` element at once instead.

### A popup that shows a different script each time

highlight.js won't highlight the same element twice: it marks the element and skips it
after that. If the popup reuses one `<code>` element, clear the mark each time:

```js
function showZScript(codeElement, source) {
	codeElement.textContent = source;
	delete codeElement.dataset.highlighted;
	hljs.highlightElement(codeElement);
}
```

`demo.html` works this way.

## Dark colors

The colors are light by default. For dark colors, add the `zscript-dark` class to the
`<code>` element or to anything around it, such as `<body>`.

To change a color, set its variable in your own CSS. The variables are at the top of
`zscript-highlight.css`. For example:

```css
.language-zscript {
	--zs-background: transparent;
	--zs-keyword: #c00;
}
```

Load your CSS after `zscript-highlight.css`. This changes both the light and dark colors. To
change only the dark ones, use `.zscript-dark .language-zscript` instead.

The CSS only applies to `language-zscript` elements, so it won't change any other
highlight.js theme on the page.

## Other class names

highlight.js also knows the language as `zs` and `zh`, so `language-zs` and
`language-zh` work too. The CSS only styles `language-zscript`, though.

## Older scripts

ZScript from every version (2.50, 2.53, 2.55, 3.0) gets highlighted. The names of the
engine's types and global objects (`npc`, `Link`, `Screen`, and so on) come from the latest
ZQuest Classic, so a name that was renamed or removed since a script was written shows as
plain text instead of in color.

## Updates

New versions of ZQuest Classic add types and keywords. The ZQuest Classic developers can
make a new copy of these files with `scripts/build_zscript_highlight.py` in the
[ZQuest Classic repository](https://github.com/ZQuestClassic/ZQuestClassic).

## License

`zscript-highlight.js`, `zscript-highlight.css` and `demo.html` come from ZQuest Classic,
which is under the [GNU GPL, version 3](https://www.gnu.org/licenses/gpl-3.0.html).
highlight.js is under the BSD 3-Clause license (see the top of `highlight.min.js`).
