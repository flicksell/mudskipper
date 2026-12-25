/**
 * Runs the library search of public/search.js: what a query has to find in the real index, and how
 * long a search takes with 5,000 libraries. Exits with 1 on a wrong answer or a slow search.
 *
 *   node checks/search.mjs
 */
import { readFileSync } from 'node:fs';
import { gzipSync } from 'node:zlib';
import vm from 'node:vm';

const read = (path) => readFileSync(new URL(path, import.meta.url), 'utf8');
vm.runInThisContext(read('../public/search.js'));
const { prepare, find } = globalThis.mudSearch;
const records = JSON.parse(read('../.data/search.json'));
const entries = prepare(records);
const errors = [];

// Query, the library that has to come first, and what it is a case of.
const first = [
	['zlib', 'zlib', 'name'],
	['ZLIB', 'zlib', 'find_package name'],
	['ZLIB::ZLIB', 'zlib', 'target'],
	['zlib.h', 'zlib', 'header'],
	['#include <zlib.h>', 'zlib', 'a pasted line'],
	['-lz', 'zlib', 'a linker flag'],
	['openssl/ssl.h', 'openssl', 'header in a folder'],
	['OpenSSL', 'openssl', 'find_package name'],
	['libssl', 'openssl', 'pkg-config module'],
	['find_package(PostgreSQL REQUIRED)', 'libpq', 'a pasted line'],
	['libpq-fe.h', 'libpq', 'header'],
	['Qt6Svg', 'qtsvg', 'find_package name'],
	['fmt::fmt', 'fmt', 'target'],
	['glfw3', 'glfw', 'pkg-config module'],
	['GLFW/glfw3.h', 'glfw', 'header in a folder'],
	['boost/asio.hpp', 'boost', 'header in a folder'],
	['SDL2::SDL2main', 'sdl2', 'target'],
	['absl::strings', 'abseil', 'target'],
];
for (const [query, name, kind] of first) {
	const found = find(entries, query)[0]?.n;
	if (found !== name) errors.push(`${kind} \`${query}\`: found ${found}, not ${name}`);
}
const among = [
	['json', 'nlohmann-json'],
	['http server', 'drogon'],
	['postgresql', 'libpqxx'],
	['compression', 'zstd'],
	['logging', 'spdlog'],
];
for (const [query, name] of among) {
	if (!find(entries, query).slice(0, 25).some((r) => r.n === name)) errors.push(`subject \`${query}\`: ${name} is not among the first 25`);
}
if (find(entries, 'liburing', { systems: ['windows'] }).length) errors.push('liburing is shown for Windows');
if (find(entries, 'no such library at all').length) errors.push('nonsense finds something');

// 5,000 libraries: the real ones over and over, each with names of its own.
const many = Array.from({ length: 5000 }, (_, i) => {
	const record = records[i % records.length];
	const round = Math.floor(i / records.length);
	if (!round) return record;
	const own = (names) => names?.map((n) => `${n}_${round}`);
	return { ...record, n: `${record.n}-${round}`, f: own(record.f), t: own(record.t), p: own(record.p), h: own(record.h), l: own(record.l) };
});
const text = `mudLibraries=${JSON.stringify(many)};`;
let started = performance.now();
const big = prepare(many);
const preparing = performance.now() - started;

// What someone types letter by letter, which is a search each.
const queries = ['openssl/ssl.h', 'nlohmann', 'ZLIB::ZLIB', 'json parser', 'q', 'compression', 'no such thing', ''].flatMap((q) =>
	Array.from({ length: q.length || 1 }, (_, i) => q.slice(0, i + 1))
);
queries.forEach((q) => find(big, q)); // warm
const times = queries
	.flatMap((q) =>
		Array.from({ length: 5 }, () => {
			started = performance.now();
			find(big, q);
			return performance.now() - started;
		})
	)
	.sort((a, b) => a - b);
const at = (share) => times[Math.floor(times.length * share)];
const kib = (bytes) => `${Math.round(bytes / 1024)} KiB`;
console.log(`${records.length} libraries: ${first.length + among.length + 2} queries checked`);
console.log(`5,000 libraries: index ${kib(text.length)}, ${kib(gzipSync(text).length)} compressed; prepared once in ${preparing.toFixed(1)} ms`);
console.log(`one search: median ${at(0.5).toFixed(2)} ms, 95% under ${at(0.95).toFixed(2)} ms, longest ${times.at(-1).toFixed(2)} ms`);
if (at(0.95) > 16) errors.push('a search takes longer than one frame of the screen (16 ms)');
for (const error of errors) console.error(`error: ${error}`);
process.exitCode = errors.length ? 1 : 0;
