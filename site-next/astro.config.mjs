import { readFileSync } from 'node:fs';
import { satteri } from '@astrojs/markdown-satteri';
import starlight from '@astrojs/starlight';
import { defineConfig } from 'astro/config';
import relativeLinks from './integrations/relative-links.mjs';

const read = (path) => JSON.parse(readFileSync(new URL(path, import.meta.url), 'utf8'));
const site = read('./site.json');
const documents = read('./.data/docs.json'); // written by `npm run data`

const slugOf = (name) => (name === 'index' ? 'docs' : `docs/${name}`);
const groups = [...new Set(documents.map((d) => d.group))];

export default defineConfig({
	site: site.origin,
	base: process.env.SITE_BASE ?? site.base,
	// `docs/adopting.html`, not a folder with an index: the address also works for a file on disk.
	build: { format: 'file' },
	prefetch: false,
	// Keeps the space between a word and the element on the next line.
	compressHTML: true,
	markdown: { processor: satteri({ features: { smartPunctuation: false } }) },
	devToolbar: { enabled: false },
	integrations: [
		starlight({
			title: 'mudskipper',
			description: 'mud builds C and C++ projects and their libraries with CMake and Ninja underneath.',
			social: [{ icon: 'github', label: 'GitHub', href: 'https://github.com/flicksell/mudskipper' }],
			customCss: ['./src/styles/site.css'],
			components: {
				Header: './src/components/Header.astro',
				Hero: './src/components/Hero.astro',
			},
			markdown: { processedDirs: ['../docs'] },
			sidebar: groups.map((group) => ({
				label: group,
				items: documents
					.filter((d) => d.group === group)
					.map((d) => ({ label: d.title, slug: slugOf(d.slug) })),
			})),
			expressiveCode: {
				shiki: { langAlias: { mud: 'shellsession' } },
				frames: { showCopyToClipboardButton: true },
				styleOverrides: {
					borderRadius: '6px',
					borderColor: 'var(--line)',
					codeFontSize: '0.8125rem',
					codeLineHeight: '1.6',
					frames: { shadowColor: 'transparent' },
				},
			},
		}),
		relativeLinks(),
	],
});
