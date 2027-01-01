# maintenance.js

The card waits for commit history before building its tabs. Closing the card invalidates its pending load and cancels its tab scans. A late response could otherwise start Code co-evolution or Permission history after the user closed the card. Reopening rebuilds the tabs and loads the last selection, allowing interrupted history to be fetched again.

Configuration file co-evolution shares the commit response with Commits. Its two panels use the same file map for types and links. Co-evolving pairs opens first.

Configuration file co-evolution and References each have an independent panel selection. Keep both selections on the card so reopening it restores the last panel in each tab. The switches stay visible above long lists.
