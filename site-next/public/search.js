/* The library search, and the search box of the header, which adds the documentation (Pagefind).
   A plain script without a build step: checks/search_speed.mjs runs this same file. */
(() => {
	'use strict';
	const SYSTEMS = ['linux', 'macos', 'windows'];

	/** What someone pastes is often a whole line: the name in it is what they look for. */
	function clean(query) {
		return query
			.trim()
			.replace(/^#\s*include\s*[<"]?([^>"]*)[>"]?.*$/i, '$1')
			.replace(/^(?:find_package|find_dependency|pkg_check_modules|pkg_search_module)\s*\(\s*([^\s)]*).*$/i, '$1')
			.replace(/^mud\s+add\s+/i, '')
			.replace(/^-l(?=\w)/, 'lib')
			.replace(/^[<"]|[>"]$/g, '')
			.toLowerCase();
	}

	/** Lower-case copies of what a search compares, made once. */
	function prepare(records) {
		return records.map((r) => ({
			record: r,
			name: r.n.toLowerCase(),
			ids: [...(r.a ? [r.a] : []), ...(r.f ?? []), ...(r.t ?? []), ...(r.p ?? []), ...(r.l ?? [])].map((s) => s.toLowerCase()),
			headers: (r.h ?? []).map((s) => s.toLowerCase()),
			subjects: [...(r.c ?? []), ...(r.k ?? [])].map((s) => s.toLowerCase()),
			about: ` ${(r.d ?? '').toLowerCase()}`,
		}));
	}

	/** How well one word fits a library; 0 when it does not. */
	function fit(entry, word) {
		if (entry.name === word) return 100;
		let best = entry.name.startsWith(word) ? 80 : word.length > 1 && entry.name.includes(word) ? 60 : 0;
		for (const id of entry.ids) {
			if (id === word) return 95;
			if (best < 70 && id.startsWith(word)) best = 70;
			else if (best < 40 && word.length > 2 && id.includes(word)) best = 40;
		}
		for (const header of entry.headers) {
			if (header === word) return 95;
			// Only the names directly under include/ are known: `openssl` stands for openssl/ssl.h.
			if (best < 85 && word.startsWith(`${header}/`)) best = 85;
			else if (best < 65 && header.startsWith(word)) best = 65;
		}
		if (best < 50) {
			for (const subject of entry.subjects) {
				if (subject === word) best = Math.max(best, 50);
				else if (best < 30 && word.length > 2 && subject.includes(word)) best = 30;
			}
		}
		if (best < 20 && entry.about.includes(` ${word}`)) best = 20;
		return best;
	}

	/** The libraries for a query, best first. Every word has to fit. `systems` are those a library
	    must work on; `category` is one it must have. */
	function find(entries, query, { systems = [], category = '' } = {}) {
		const words = clean(query).split(/\s+/).filter(Boolean);
		const found = [];
		for (const entry of entries) {
			const { record } = entry;
			if (category && !record.c?.includes(category)) continue;
			if (!systems.every((s) => record.s[SYSTEMS.indexOf(s)] === 'p')) continue;
			let score = 1;
			for (const word of words) {
				const points = fit(entry, word);
				if (!points) {
					score = 0;
					break;
				}
				score += points;
			}
			if (score) found.push({ record, score });
		}
		const order = (a, b) => (a < b ? -1 : a > b ? 1 : 0);
		found.sort((a, b) =>
			words.length
				? b.score - a.score || (b.record.u ?? 0) - (a.record.u ?? 0) || order(a.record.n, b.record.n)
				: order(a.record.n, b.record.n)
		);
		return found.map((f) => f.record);
	}

	globalThis.mudSearch = { clean, prepare, find };
	if (typeof document === 'undefined') return;

	const root = new URL('.', document.currentScript.src);
	const element = (tag, attributes = {}, ...children) => {
		const made = document.createElement(tag);
		for (const [key, value] of Object.entries(attributes)) made.setAttribute(key, value);
		made.append(...children);
		return made;
	};

	let index;
	/** The index is a script, not JSON to fetch: that also loads for a page opened from a file. */
	function libraries() {
		index ??= new Promise((resolve, reject) => {
			const script = element('script', { src: new URL('library-index.js', root) });
			script.onload = () => resolve(prepare(globalThis.mudLibraries));
			script.onerror = () => {
				index = undefined;
				reject(new Error('The library index did not load.'));
			};
			document.head.append(script);
		});
		return index;
	}

	let pagefind;
	async function documentation(query) {
		if (location.protocol === 'file:') return null;
		pagefind ??= (async () => {
			const module = await import(new URL('pagefind/pagefind.js', root));
			await module.options({ baseUrl: root.pathname, excerptLength: 18 });
			return module;
		})();
		const { results } = await (await pagefind).search(query);
		return Promise.all(results.slice(0, 6).map((r) => r.data()));
	}

	// Links name folders, as a server reads them; a file on disk needs the page's own name.
	if (location.protocol === 'file:') {
		document.addEventListener(
			'click',
			(event) => {
				const link = event.target.closest?.('a[href]');
				if (link?.protocol === 'file:' && link.pathname.endsWith('/')) link.pathname += 'index.html';
			},
			true
		);
	}

	// -- The header's search box ------------------------------------------------

	const dialog = document.querySelector('[data-search]');
	const input = dialog.querySelector('input');
	const results = dialog.querySelector('#search-results');
	const status = dialog.querySelector('[role=status]');
	const hint = results.firstElementChild;
	const options = () => [...results.querySelectorAll('[role=option]')];
	let asked = 0;

	function select(option) {
		for (const each of options()) each.setAttribute('aria-selected', String(each === option));
		if (option) {
			input.setAttribute('aria-activedescendant', option.id);
			option.scrollIntoView({ block: 'nearest' });
		} else {
			input.removeAttribute('aria-activedescendant');
		}
	}

	function group(id, title, rows) {
		const heading = element('p', { id: `search-${id}`, class: 'search-group' }, title);
		const made = element('div', { role: 'group', 'aria-labelledby': `search-${id}` }, heading);
		rows.forEach((row, i) => {
			const option = element('a', { role: 'option', id: `search-${id}-${i}`, href: row.href, tabindex: '-1' });
			option.append(element('strong', {}, row.title));
			if (row.detail) option.append(' ', element('small', {}, row.detail));
			if (row.text) option.append(element('span', {}, row.text));
			made.append(option);
		});
		return made;
	}

	/** Why a library is in the results, when its name does not say it. */
	function because(record, query) {
		const word = clean(query);
		if (record.n.includes(word)) return record.v;
		const names = [...(record.h ?? []), ...(record.f ?? []), ...(record.t ?? []), ...(record.p ?? [])];
		const name = names.find((n) => n.toLowerCase().includes(word) || word.startsWith(`${n.toLowerCase()}/`));
		return name ? `${record.v}, ${name}` : record.v;
	}

	const plain = (html) => new DOMParser().parseFromString(html, 'text/html').body.textContent;

	async function show() {
		const query = input.value.trim();
		const turn = ++asked;
		if (!query) {
			results.replaceChildren(hint);
			status.textContent = '';
			select(null);
			return;
		}
		const found = find(await libraries(), query);
		if (turn !== asked) return;
		const parts = [];
		if (found.length) {
			const rows = found.slice(0, 6).map((r) => ({
				href: new URL(`lib/${r.n}/`, root),
				title: r.a ? `${r.a} (${r.n})` : r.n,
				detail: because(r, query),
				text: r.d ?? '',
			}));
			if (found.length > 6) {
				rows.push({
					href: new URL(`lib/?q=${encodeURIComponent(query)}`, root),
					title: `All ${found.length} libraries for “${query}”`,
				});
			}
			parts.push(group('libraries', 'Libraries', rows));
		}
		results.replaceChildren(...parts);
		status.textContent = 'Searching the documentation';
		select(options()[0]);

		let pages;
		try {
			pages = await documentation(query);
		} catch {
			pages = undefined;
		}
		if (turn !== asked) return;
		if (pages?.length) {
			const rows = pages.map((page) => {
				const best = page.sub_results?.[0];
				const section = best && best.title !== page.meta.title ? best.title : '';
				return { href: best?.url ?? page.url, title: page.meta.title, detail: section, text: plain(best?.excerpt ?? page.excerpt) };
			});
			results.append(group('docs', 'Documentation', rows));
			if (!found.length) select(options()[0]);
		}
		const count = (n, one, many) => `${n} ${n === 1 ? one : many}`;
		status.textContent =
			pages === null
				? `${count(found.length, 'library', 'libraries')}. The documentation can be searched when the site is served, not from a file.`
				: pages === undefined
					? `${count(found.length, 'library', 'libraries')}. The documentation search did not load.`
					: `${count(found.length, 'library', 'libraries')}, ${count(pages.length, 'page', 'pages')} of documentation`;
	}

	function open() {
		if (dialog.open) return;
		dialog.showModal();
		input.select();
		libraries().catch(() => {});
	}

	document.querySelector('[data-search-open]').addEventListener('click', open);
	document.addEventListener('keydown', (event) => {
		const typing = event.target.closest?.('input, textarea, select, [contenteditable]');
		if ((event.key === '/' && !typing) || (event.key.toLowerCase() === 'k' && (event.metaKey || event.ctrlKey))) {
			event.preventDefault();
			open();
		}
	});
	dialog.addEventListener('click', (event) => {
		if (event.target === dialog) dialog.close();
	});
	input.addEventListener('input', () => {
		show().catch((error) => {
			status.textContent = error.message;
		});
	});
	input.addEventListener('keydown', (event) => {
		const all = options();
		const at = all.findIndex((o) => o.getAttribute('aria-selected') === 'true');
		if (event.key === 'ArrowDown' || event.key === 'ArrowUp') {
			event.preventDefault();
			if (all.length) select(all[(at + (event.key === 'ArrowDown' ? 1 : -1) + all.length) % all.length]);
		} else if (event.key === 'Enter') {
			event.preventDefault();
			all[at]?.click();
		}
	});

	// -- The list of all libraries ----------------------------------------------

	const list = document.querySelector('[data-library-list]');
	if (!list) return;
	const form = document.querySelector('[data-library-search]');
	const rows = new Map([...list.children].map((row) => [row.dataset.name, row]));
	const total = document.querySelector('[data-library-count]');
	const none = document.querySelector('[data-library-none]');

	async function filter() {
		const data = new FormData(form);
		const wanted = { systems: data.getAll('system'), category: data.get('category') };
		const query = data.get('q');
		const found = find(await libraries(), query, wanted);
		list.replaceChildren(...found.map((r) => rows.get(r.n)));
		total.textContent = found.length === rows.size ? `${rows.size} libraries` : `${found.length} of ${rows.size} libraries`;
		none.hidden = found.length > 0;
		const address = new URLSearchParams([...data].filter(([, value]) => value));
		try {
			history.replaceState(null, '', String(address) ? `?${address}` : location.pathname);
		} catch {
			// A page opened from a file may not change its address.
		}
	}

	const given = new URLSearchParams(location.search);
	form.elements.q.value = given.get('q') ?? '';
	form.elements.category.value = given.get('category') ?? '';
	for (const box of form.querySelectorAll('[name=system]')) box.checked = given.getAll('system').includes(box.value);
	const run = () =>
		filter().catch((error) => {
			total.textContent = error.message;
		});
	form.hidden = false;
	form.addEventListener('input', run);
	form.addEventListener('submit', (event) => {
		event.preventDefault();
		list.querySelector('a')?.click();
	});
	// Down from the search box goes through the results.
	document.addEventListener('keydown', (event) => {
		if (event.key !== 'ArrowDown' && event.key !== 'ArrowUp') return;
		const links = [...list.querySelectorAll('h2 a')];
		const at = links.indexOf(document.activeElement);
		if (document.activeElement !== form.elements.q && at < 0) return;
		event.preventDefault();
		const next = at + (event.key === 'ArrowDown' ? 1 : -1);
		(next < 0 ? form.elements.q : links[Math.min(next, links.length - 1)])?.focus();
	});
	if (location.search) run();
})();
