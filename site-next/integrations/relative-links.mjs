import { readdir, readFile, writeFile } from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

/**
 * Makes every page work under any base path and as a file on disk: links to the site itself become
 * relative to the page, and a script that imports nothing becomes a plain one, because browsers
 * refuse module scripts of `file:` pages. (The one left marks the section being read in a table of
 * contents.) 404.html stays as it is: a server answers with it at any address.
 */
export default function relativeLinks() {
	let base = '/';
	let whole = '';
	return {
		name: 'relative-links',
		hooks: {
			'astro:config:done': ({ config }) => {
				base = config.base.endsWith('/') ? config.base : `${config.base}/`;
				whole = new URL(base, config.site).href;
			},
			'astro:build:done': async ({ dir }) => {
				const root = fileURLToPath(dir);
				const files = await readdir(root, { recursive: true });
				const plain = [];
				for (const file of files.filter((f) => f.startsWith('_astro') && f.endsWith('.js'))) {
					const text = await readFile(path.join(root, file), 'utf8');
					if (/\b(import|export)\s*["'{*]/.test(text)) continue;
					await writeFile(path.join(root, file), `(()=>{${text}\n})();`);
					plain.push(file);
				}
				// Notes link by the whole address, which their JSON needs; canonical links keep it.
				const links = new RegExp(`(<a\\b[^>]*?\\shref=")${RegExp.escape(whole)}([^"]*)"`, 'g');
				const own = new RegExp(`(\\s(?:href|src)=")${RegExp.escape(base)}(?!/)([^"]*)"`, 'g');
				for (const file of files.filter((f) => f.endsWith('.html') && f !== '404.html')) {
					const up = '../'.repeat(file.split(path.sep).length - 1) || './';
					const relative = (_, before, rest) => `${before}${up}${rest}"`;
					const text = await readFile(path.join(root, file), 'utf8');
					await writeFile(
						path.join(root, file),
						text
							.replace(links, relative)
							.replace(own, relative)
							.replace(/<script type="module" src="([^"]+)"/g, (tag, src) =>
								plain.some((name) => src.endsWith(name)) ? `<script defer src="${src}"` : tag
							)
					);
				}
			},
		},
	};
}
