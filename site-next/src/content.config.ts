import { readdirSync, readFileSync } from 'node:fs';
import path from 'node:path';
import { pathToFileURL } from 'node:url';
import { docsSchema } from '@astrojs/starlight/schema';
import { defineCollection } from 'astro:content';
import { z } from 'astro/zod';
import type { LoaderContext } from 'astro/loaders';
import { tool, toolUrl } from '../settings.mjs';

const REPOSITORY = toolUrl;
const read = (file: string) => readFileSync(path.join(process.cwd(), file), 'utf8');

interface Document {
	slug: string;
	title: string;
	description: string;
}

/** The library that each folder of the mud index holds, by the name it gives itself. */
let named: Map<string, string> | undefined;
const folders = () =>
	(named ??= new Map(
		readdirSync(path.join(process.cwd(), '.data/libraries')).map((file) => {
			const { folder, name } = JSON.parse(read(`.data/libraries/${file}`));
			return [folder, name];
		})
	));

/** A link of a file in docs/, as the site has it: to a page of the site when there is one, and to
 * the repository when not. */
function documentLink(target: string, base: string, documents: Set<string>): string {
	if (/^([a-z]+:|#)/.test(target)) return target;
	const url = new URL(target, 'file:///docs/');
	const found = /^\/docs\/([^/]+)\.md$/.exec(url.pathname);
	if (found && documents.has(found[1]!)) {
		return `${base}/docs/${found[1] === 'index' ? '' : `${found[1]}/`}${url.hash}`;
	}
	const library = /^\/index\/libraries\/([^/]+)(?:\/|\/library\.toml)?$/.exec(url.pathname);
	if (library && folders().has(library[1]!)) return `${base}/lib/${folders().get(library[1]!)}/`;
	if (['/docs/libraries.md', '/index/libraries/'].includes(url.pathname)) return `${base}/lib/`;
	return `${REPOSITORY}/${url.pathname.endsWith('/') ? 'tree' : 'blob'}/main${url.pathname}${url.hash}`;
}

/** Rewrites the links of Markdown text, leaving code as it is. */
function rewriteLinks(markdown: string, link: (target: string) => string): string {
	let fence = '';
	return markdown
		.split('\n')
		.map((line) => {
			const mark = /^\s*(`{3,}|~{3,})/.exec(line)?.[1];
			if (mark && (!fence || mark.startsWith(fence))) {
				fence = fence ? '' : mark;
				return line;
			}
			if (fence) return line;
			return line.replace(/(`+)[^`]*\1|\]\(([^)\s]+)\)/g, (all, _, target) => (target ? `](${link(target)})` : all));
		})
		.join('\n');
}

/** The user documents, read where they are: docs/ has no front matter, so the title is the first
 * heading and the rest comes from the list in site/build.py. */
const documents = {
	name: 'user-documents',
	load: async ({ store, parseData, renderMarkdown, generateDigest, config }: LoaderContext) => {
		store.clear();
		const list: Document[] = JSON.parse(read('.data/docs.json'));
		const slugs = new Set(list.map((d) => d.slug));
		const base = config.base.replace(/\/$/, '');
		for (const { slug, description } of list) {
			const file = path.join(tool, 'docs', `${slug}.md`);
			const text = readFileSync(file, 'utf8');
			const title = /^# (.+)$/m.exec(text)![1]!;
			const body = rewriteLinks(text.replace(/^# .+\n/m, ''), (t) => documentLink(t, base, slugs));
			const id = slug === 'index' ? 'docs' : `docs/${slug}`;
			const data = await parseData({
				id,
				data: { title: title.replaceAll('`', ''), description, editUrl: `${REPOSITORY}/edit/main/docs/${slug}.md` },
			});
			const rendered = await renderMarkdown(body, { fileURL: pathToFileURL(file) });
			store.set({ id, data, body, rendered, digest: generateDigest(text) });
		}
	},
};

/** What data/build_data.py wrote of each library, with its Markdown rendered. */
const libraries = {
	name: 'libraries',
	load: async ({ store, parseData, renderMarkdown, generateDigest }: LoaderContext) => {
		store.clear();
		for (const file of readdirSync(path.join(process.cwd(), '.data/libraries')).sort()) {
			const text = read(`.data/libraries/${file}`);
			const library = JSON.parse(text);
			const html: Record<string, string> = {};
			const blocks = [
				library.use.notes,
				library.defaults.notes,
				library.needsText,
				library.platformsText,
				library.warningsText,
				...library.versions.map((v: any) => v.notes),
			];
			const inSentences = [
				library.defaults.build,
				library.systemsWhy,
				...library.warnings,
				...library.needs.flatMap((n: any) => [n.for, n.note, n.setText]),
				...library.defaults.options.map((o: any) => o.why),
				...library.platforms.map((p: any) => p.detail),
				...library.machine.programs.flatMap((p: any) => p.programs.map((t: any) => t.from)),
			];
			for (const markdown of blocks.filter(Boolean)) html[markdown] = (await renderMarkdown(markdown)).html;
			for (const markdown of new Set<string>(inSentences.filter(Boolean))) {
				html[markdown] = (await renderMarkdown(markdown)).html.trim().replace(/^<p>([\s\S]*)<\/p>$/, '$1');
			}
			const id = library.name;
			store.set({ id, data: await parseData({ id, data: { library, html } }), digest: generateDigest(text) });
		}
	},
};

export const collections = {
	docs: defineCollection({ loader: documents, schema: docsSchema() }),
	libraries: defineCollection({
		loader: libraries,
		schema: z.object({ library: z.any(), html: z.record(z.string(), z.string()) }),
	}),
};
