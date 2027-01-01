# references.js

The commit and file panels share one reference response and the same coverage warnings. Open the commit panel first. Its groups require at least two references to a known deletion or rename commit. Show how many broken references are visible only by file so an empty commit list cannot be mistaken for a clean repository. Render file details on first selection and retain them when switching panels.

The commit groups lead back to the diff and the current lines to edit. A reference could have been added after its target disappeared, so the heading describes the change to the target. Build each group's list on first expansion to avoid rendering all the file evidence twice up front.
