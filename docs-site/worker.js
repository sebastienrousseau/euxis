// SPDX-License-Identifier: AGPL-3.0-only

// Runs only for directory URLs and /404.html (assets.run_worker_first in
// wrangler.jsonc); every file URL is served by static assets alone.
// html_handling is none, so a directory URL (/, /api/) is served here
// from its index.html. A missing path gets 404.html with a 404 status
// (not_found_handling); /404.html itself would otherwise answer 200,
// which search engines report as a soft 404.
export default {
  async fetch(request, env) {
    const url = new URL(request.url);
    if (url.pathname.endsWith("/")) {
      const page = await env.ASSETS.fetch(new URL(`${url.pathname}index.html`, url), request);
      if (page.status !== 404) return page;
    }
    const missing = await env.ASSETS.fetch(new URL("/404.html", url));
    return new Response(missing.body, { status: 404, headers: missing.headers });
  },
};
