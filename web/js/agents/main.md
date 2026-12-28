# main.js

The page loads one native ES module from `index.html`. The existing C++ server serves each import directly. Keeping the browser as the module loader lets a maintainer change a file and reload the page without a build step.

Only `main.js` looks up elements and attaches listeners at startup. Tests can import the feature modules without creating a document.

- `suggestions.js` handles repository completion. The form starts an analysis for both typed and selected repositories.
- `analysis.js` runs the preview and background scan and builds the results from `summary.js`, the two cards and `tiles.js`.
- `analytics/` and `maintenance/` each have a module for the card and one per tab. Each card owns its open state and selected tab. Each card supplies its own summary button.
- `analytics/permissions/` contains the permission reports. Permission history also uses the rule labels and lists in this directory.
- `charts/` draws the charts. `shared/` contains request handling, common controls, formatting and file types. These modules can be used by either card without loading the other card.

## Preparing reports

Modules named `*-data.js` turn API replies into plain values, arrays and maps. The corresponding view builds the DOM and handles interaction. The data modules can run in Node without a browser or a simulated document. `shared/files.js` handles file grouping, and the permission report also uses `rules.js` and `findings.js` for calculations.

## Tests

`web/package.json` marks the browser files as ES modules for Node. The CommonJS tests load them directly with `require()` on Node 20.19 or a newer release that supports loading ES modules this way. There are no packages to install.

Run `node --test web/tests/*.test.cjs` from the repository root to check the report calculations, scans and panel interactions with sample responses.
