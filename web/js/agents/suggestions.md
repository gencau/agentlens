# suggestions.js

- **Suggestions don't pop open after an analysis starts.** The owner's repositories are fetched for the `<datalist>` after a 300 ms pause in typing. Pressing Enter or Analyze before that list arrives used to let it fill the datalist while the field still had focus, and the browser then opened it over the results. The submit handler now unlinks the field from the datalist (removes its `list` attribute) and the first `input` listener links it again on the next keystroke. The request isn't cancelled: the list still loads in the background and is ready when the user types again.
