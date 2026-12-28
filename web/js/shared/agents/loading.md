# loading.js

The repository scan and Code co-evolution share an elapsed timer, status and Stop control. Keep those elements in place between batches so that the animation continues and focus stays on Stop. The repository preview uses inline controls. Code co-evolution includes the walking agent. Both callers end the timer in a `finally` block.
