/**
 * Uses the search box and the list of libraries of the built site as someone with a keyboard does,
 * in a simulated page (jsdom), and asks Pagefind's index a question. Exits with 1 on a wrong result.
 *
 *   node checks/search_box.mjs
 */
import assert from 'node:assert/strict';
import { readFile } from 'node:fs/promises';
import { createServer } from 'node:http';
import path from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';
import { JSDOM, VirtualConsole } from 'jsdom';

const dist = fileURLToPath(new URL('../dist/', import.meta.url));

async function page(name, query = '') {
	const url = `${pathToFileURL(path.join(dist, name))}${query}`;
	const dom = new JSDOM(await readFile(path.join(dist, name), 'utf8'), {
		url,
		runScripts: 'dangerously',
		resources: 'usable',
		pretendToBeVisual: true,
		virtualConsole: new VirtualConsole(), // jsdom has no localStorage for files, which the theme asks for
		beforeParse(window) {
			// What jsdom lacks of a browser.
			window.matchMedia = () => ({ matches: false, addEventListener() {} });
			window.HTMLElement.prototype.scrollIntoView = () => {};
			window.HTMLDialogElement.prototype.showModal ??= function () {
				this.open = true;
			};
			window.IntersectionObserver ??= class {
				observe() {}
				disconnect() {}
			};
			window.ResizeObserver ??= class {
				observe() {}
			};
		},
	});
	await new Promise((resolve) => dom.window.addEventListener('load', resolve));
	return dom.window;
}

const until = async (what, test) => {
	for (let i = 0; i < 200; i++) {
		if (test()) return;
		await new Promise((resolve) => setTimeout(resolve, 10));
	}
	assert.fail(`waited in vain for ${what}`);
};
const press = (target, key, more = {}) =>
	target.dispatchEvent(new target.ownerDocument.defaultView.KeyboardEvent('keydown', { key, bubbles: true, cancelable: true, ...more }));
const type = (input, text) => {
	input.value = text;
	input.dispatchEvent(new input.ownerDocument.defaultView.Event('input', { bubbles: true }));
};

// The header's search box, from a library's page.
{
	const { document } = await page('lib/drogon/index.html');
	const dialog = document.querySelector('[data-search]');
	const input = dialog.querySelector('input');
	const options = () => [...dialog.querySelectorAll('[role=option]')];
	const selected = () => options().findIndex((o) => o.getAttribute('aria-selected') === 'true');
	press(document.body, '/');
	assert.ok(dialog.open, '`/` opens the search');
	type(input, 'openssl/ssl.h');
	await until('results', () => options().length);
	assert.match(options()[0].href, /\/lib\/openssl\/$/);
	assert.equal(selected(), 0);
	type(input, 'json');
	await until('more results', () => options().length === 7);
	press(input, 'ArrowDown');
	assert.equal(selected(), 1);
	assert.equal(input.getAttribute('aria-activedescendant'), options()[1].id);
	press(input, 'ArrowUp');
	press(input, 'ArrowUp');
	assert.equal(selected(), 6, 'up from the first goes to the last');
	assert.match(options()[6].href, /\/lib\/\?q=json$/);
	type(input, 'qqqqqq');
	await until('no results', () => options().length === 0);
}

// The list of libraries, with a query in its address.
{
	const { document } = await page('lib/index.html', '?q=compression&system=windows');
	const list = document.querySelector('[data-library-list]');
	const form = document.querySelector('[data-library-search]');
	const shown = () => [...list.children].map((row) => row.dataset.name);
	await until('the filter', () => / of /.test(document.querySelector('[data-library-count]').textContent));
	assert.ok(shown().includes('zlib') && !shown().includes('fmt'));
	assert.equal(form.hidden, false);
	type(form.elements.q, 'ZLIB::ZLIB');
	await until('one library', () => shown()[0] === 'zlib');
	form.elements.q.focus();
	press(form.elements.q, 'ArrowDown');
	assert.equal(document.activeElement.textContent, 'zlib', 'down goes to the first result');
	press(document.activeElement, 'ArrowUp');
	assert.equal(document.activeElement, form.elements.q);
	type(form.elements.q, 'qqqqqq');
	await until('the empty list', () => !document.querySelector('[data-library-none]').hidden);
}

// The documentation's index, asked over HTTP as a browser asks it.
{
	const server = createServer(async (request, response) => {
		try {
			response.end(await readFile(path.join(dist, new URL(request.url, 'http://site').pathname)));
		} catch {
			response.writeHead(404).end();
		}
	});
	await new Promise((resolve) => server.listen(0, '127.0.0.1', resolve));
	const root = `http://127.0.0.1:${server.address().port}/`;
	const pagefind = await import(pathToFileURL(path.join(dist, 'pagefind/pagefind.js')));
	await pagefind.options({ basePath: `${root}pagefind/`, baseUrl: '/' });
	for (const [query, expected] of [
		['from-machine', '/docs/adopting/'],
		['lockfile', '/docs/dependencies/'],
		['compilers tested weekly', '/docs/compilers/'],
	]) {
		const { results } = await pagefind.search(query);
		const urls = (await Promise.all(results.slice(0, 6).map((r) => r.data()))).map((d) => d.url);
		assert.ok(urls.includes(expected), `\`${query}\` finds ${urls}, not ${expected}`);
	}
	await pagefind.destroy();
	server.close();
}
console.log('The search box, the list and the documentation search work.');
process.exit(0);
