# tabs.js

A card and its summary button are built together. Direct references keep their visibility, focus and accessibility attributes in sync even while the next result is being assembled.

Each tab carries its panel and optional load and cancel functions. Mouse and keyboard selection use the same path. Selecting another tab lets work continue in the background. Cancel all tabs when their owner discards them, since a scan can still be running in a hidden tab.

Initial selection sets up the controls. Loading waits until the card opens or an open card has been restored after a refresh.

A nested tab list can supply an accessible label and its own selection state. Each list needs a distinct ID prefix so arrow keys and panel references stay local to that list.
