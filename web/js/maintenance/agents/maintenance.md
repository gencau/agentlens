# maintenance.js

The card waits for commit history before building its tabs. Closing the card invalidates its pending load and cancels its tab scans. A late response could otherwise start Code co-evolution or Permission history after the user closed the card. Reopening rebuilds the tabs and loads the last selection, allowing interrupted history to be fetched again.

The commits and mirror panels both use the current analysis to look up files by path. Passing them the same map keeps types and links together and avoids a dependency from a panel back to the card.
