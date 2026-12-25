import { readFileSync } from 'node:fs';

/** The library search's index, as a script: public/search.js says why. */
export const GET = () =>
	new Response(`mudLibraries=${readFileSync('.data/search.json', 'utf8').trim()};\n`, {
		headers: { 'content-type': 'text/javascript' },
	});
