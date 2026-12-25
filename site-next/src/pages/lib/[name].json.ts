import { readFileSync } from 'node:fs';
import { getCollection } from 'astro:content';

export const getStaticPaths = async () =>
	(await getCollection('libraries')).map(({ id }) => ({ params: { name: id } }));

export const GET = ({ params }: { params: { name: string } }) =>
	new Response(readFileSync(`.data/libraries/${params.name}.json`, 'utf8'));
