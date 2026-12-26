import { readFileSync } from 'node:fs';
import { satteri } from '@astrojs/markdown-satteri';
import starlight from '@astrojs/starlight';
import { defineConfig } from 'astro/config';
import relativeLinks from './integrations/relative-links.mjs';
import { base, mudskipper, origin } from './settings.mjs';

const documents = JSON.parse(readFileSync(new URL('./.data/docs.json', import.meta.url), 'utf8')); // written by `npm run data`

const slugOf = (name) => (name === 'index' ? 'docs' : `docs/${name}`);
const groups = [...new Set(documents.map((d) => d.group))];

// A terminal session of the documents: what is typed stands out from what is printed.
const session = {
	name: 'mud',
	scopeName: 'source.mud-session',
	patterns: [
		{ match: '^(\\$) (.*)$', captures: { 1: { name: 'comment' }, 2: { name: 'entity.name.function' } } },
		{ match: '^(error|warning):', name: 'keyword.control' },
	],
	repository: {},
};

export default defineConfig({
	site: origin,
	base,
	trailingSlash: 'always',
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
			disable404Route: true, // src/pages/404.astro
			customCss: ['./src/styles/site.css'],
			components: {
				Header: './src/components/Header.astro',
				Hero: './src/components/Hero.astro',
			},
			markdown: { processedDirs: [`${mudskipper}/docs`] },
			sidebar: groups.map((group) => ({
				label: group,
				items: documents
					.filter((d) => d.group === group)
					.map((d) => ({ label: d.title, slug: slugOf(d.slug) })),
			})),
			expressiveCode: {
				shiki: { langs: [session] },
				defaultProps: { frame: 'none' },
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
