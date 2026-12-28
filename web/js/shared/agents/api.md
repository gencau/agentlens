# api.js

A branch can move between requests. Each call to `analysisApi` captures the repository, branch and SHA of a single file list. This keeps later requests and links tied to the displayed result, even if a different analysis starts before a reply arrives.

Timeline and Maintenance both need commit history. `getCommits` shares the pending promise within that result. Both callers read the same response without changing it. Closing Maintenance cancels its interest in the result while Timeline can still use the pending request. Once the request settles, a later call can fetch history that was interrupted.

Completing a scan can add files at the same SHA. The full result has its own pending promise, so the preview request cannot supply or clear the full result's history.
