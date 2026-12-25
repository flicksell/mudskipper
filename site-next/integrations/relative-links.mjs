import { readdir, readFile, writeFile } from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

/**
 * Makes every page work under any base path and as a file on disk: links to the site itself become
 * relative to the page, and a script that imports nothing becomes a plain one, because browsers
 * refuse module scripts of `file:` pages. (What is left marks the section being read in the table
 * of contents, which works without.) 404.html stays as it is: a server answers with it at any address.
 */
export default function relativeLinks() {
	let base = '/';
	return {
		name: 'relative-links',
		hooks: {
			'astro:config:done': ({ config }) => {
				base = config.base.endsWith('/') ? config.base : `${config.base}/`;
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
				for (const file of files.filter((f) => f.endsWith('.html') && f !== '404.html')) {
					const up = '../'.repeat(file.split(path.sep).length - 1);
					const text = await readFile(path.join(root, file), 'utf8');
					const attribute = new RegExp(`(\\s(?:href|src)=")${base}([^"]*)"`, 'g');
					await writeFile(
						path.join(root, file),
						text
							.replace(attribute, (_, before, rest) => `${before}${up}${rest || 'index.html'}"`)
							.replace(new RegExp(`(\\s(?:href|src)=")${base.slice(0, -1)}"`, 'g'), `$1${up}index.html"`)
							.replace(/<script type="module" src="([^"]+)"/g, (tag, src) =>
								plain.some((file) => src.endsWith(file)) ? `<script defer src="${src}"` : tag
							)
					);
				}
			},
		},
	};
}
