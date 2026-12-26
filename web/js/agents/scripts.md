# scripts (scripts.js)

The whole web page: the repository field with its suggestions, the analysis results (summary, tiles), and the Analytics and Maintenance cards with their tabs, each fetched from the server's `/api/...` routes.

## Design

- **Suggestions don't pop open after an analysis starts.** The owner's repositories are fetched for the `<datalist>` after a 300 ms pause in typing. Pressing Enter or Analyze before that list arrives used to let it fill the datalist while the field still had focus, and the browser then opened it over the results. The submit handler now unlinks the field from the datalist (removes its `list` attribute) and the first `input` listener links it again on the next keystroke. The request isn't cancelled: the list still loads in the background and is ready when the user types again.
- **Each analysis starts from a clean state.** `showResults` sets `analyticsOpen` and `maintenanceOpen` to false and `analyticsTab` and `maintenanceTab` to 0 before it builds anything. It must happen before `buildSummary`, because the Analytics and Maintenance buttons are drawn from those flags: resetting `maintenanceOpen` afterwards (as before December 2026) left the button shown as pressed for the next repository while its card was closed. Within one analysis, a card still reopens on the tab chosen last.
