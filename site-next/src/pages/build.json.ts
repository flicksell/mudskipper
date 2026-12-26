import { readFileSync } from 'node:fs';

/** The commits this site is made from: .github/workflows/deploy.yml reads it back. */
export const GET = () => new Response(readFileSync('.data/build.json', 'utf8'));
