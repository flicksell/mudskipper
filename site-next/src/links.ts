/** Addresses of the site, under whatever base path site.json gives it. */
const base = import.meta.env.BASE_URL.replace(/\/$/, '');

export const to = (path: string) => `${base}/${path}`;
export const library = (name: string) => to(`lib/${name}/`);
