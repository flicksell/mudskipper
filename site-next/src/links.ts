/** Addresses of the site, under whatever base path site.json gives it. */
const base = import.meta.env.BASE_URL.replace(/\/$/, '');

export const to = (path: string) => `${base}/${path}`;
/** A file or folder of mudskipper's repository. */
export const repository = (path: string) => `https://github.com/flicksell/mudskipper/blob/main/${path}`;
export const library = (name: string) => to(`lib/${name}/`);
