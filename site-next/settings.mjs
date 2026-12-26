import { readFileSync } from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

/** The settings of site.json for the build; data/settings.py is the same for the scripts. */
export const root = path.dirname(fileURLToPath(import.meta.url));
const file = JSON.parse(readFileSync(path.join(root, 'site.json'), 'utf8'));

export const origin = file.origin;
export const base = process.env.SITE_BASE ?? file.base;
export const tool = path.resolve(root, process.env.MUDSKIPPER ?? file.tool.path);
export const toolUrl = file.tool.url;
