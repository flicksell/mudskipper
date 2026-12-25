import { readFileSync } from 'node:fs';

export const GET = () => new Response(readFileSync('.data/llms.txt', 'utf8'));
