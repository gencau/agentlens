# commit-chart.js

Set the SVG height from `LINE_CHART` when creating it. Otherwise the first draw changes the observed plot from the browser's default 150px to 170px during the resize callback. Chrome then defers another resize notification and reports a loop. The width and view box still follow the measured plot width.
