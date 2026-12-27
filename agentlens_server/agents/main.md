# main (main.cpp)

Starts the HTTPS server on localhost:8080: the `/api/...` routes, which hand the work to the `handle...` functions in `handlers/` (one module per topic, listed in `handlers/agents/endpoints.md`), and the web page's files from `AGENTLENS_WEB_DIR`.

## Design

- Code co-evolution passes the connection check down to GitHub calls, including the commit-file workers. The request stays alive until those workers have joined.
- Analyze and Permission history pass the connection check to the directory walk. When the browser cancels a scan or switches earlier commits, the worker can stop between GitHub calls. The request stays alive for the duration of that walk.

- **Web files are sent with `Cache-Control: no-cache`.** Without it, httplib sends only `ETag` and `Last-Modified`, and the browser may keep using its copy of a file for a while without asking. After a change, that mixed a new `scripts.js` with an old `style.css`: the waiting animation showed as large black shapes, because the new SVG had none of its styles. `no-cache` doesn't stop caching. The browser keeps its copy but asks first, and httplib answers `304 Not Modified` with no body when the file hasn't changed, so the check is cheap.
  - This is the development setup. AgentLens is meant to be deployed to a public server later. Revisit this then: the usual setup there is cache busting (a version or content hash in each web file's name or URL, set in `index.html`) with a long `max-age`, so browsers stop re-checking and a changed file gets a new URL.
