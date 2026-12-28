# index.html

The page links the stylesheets directly so the browser can discover them together while parsing the head. The server serves the files from `web/` without a bundling step.

Link order controls the cascade. Load `base.css` first for both themes and page defaults, then `shared.css` for controls, cards and file paths and `tables.css` for tables and meters. Feature styles follow these defaults. Keep `analytics.css` before `tiles.css` because tiles override the size and color of the distribution charts.

Keep media queries with the feature they change. The narrow layout for the timeline lives in `analytics.css`, and the reduced motion settings live with the animation in `loading.css`.
